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
  setup(type,fc,res,sr){this.type=type;if(type===7&&this.zdf)fc*=.5774;/* 3 equal poles peak at sqrt(3)*fc */const g=Math.tan(3.141592654*Math.min(fc,sr*.45)/sr);this.g=g;this.G=g/(1+g);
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
        const n=this.type===7?3:4,G=this.G;let y;
        if(this.zdf){/* zero-delay feedback (Zavalishin, The Art of VA Filter Design): solve the linear loop for this sample's output,
           then saturate the input with that estimate (Huovilainen-style), so resonance stays tuned to the cutoff at any frequency */
          const b=1-G;let S=0,gp=1;for(let i=n-1;i>=0;i--){S+=gp*b*s[o+4+i];gp*=G}const k=this.lk*(n===3?1.9:1),est=(gp*x+S)/(1+k*gp);y=ftanh(x-k*est)}
        else y=ftanh(x-this.lk*s[o+8]);
        for(let i=0;i<n;i++){const v=(y-s[o+4+i])*G,q=v+s[o+4+i];s[o+4+i]=q+v;y=q}s[o+8]=y;return y*(1+this.lk*(this.zdf&&n===3?.62:.25))}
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
/* pre-filter drive: 0 Off 1 Tube 2 Overdrive 3 Hard clip 4 Fold 5 Rectify 6 Asym 7 Fuzz 8 Diode 9 Diode asym 10 Transformer 11 OTA 12 Op-amp */
function cleanKnee(x){const a=Math.abs(x);return a<3?x:Math.sign(x)*(3+.5*Math.tanh((a-3)/.5))}
/* pre-drive with first-order ADAA (Parker, Zavalishin & Le Bivic, DAFx-16; Bilbao et al. 2017): f = the curve, F = its antiderivative,
   in u = x*gain. Used when Wave DNA is on; Classic keeps the plain curve below. */
const pdL=u=>{const a=Math.abs(u);return a+Math.log1p(Math.exp(-2*a))-.6931471806};
const pdAs=(u,k)=>(u*Math.asinh(k*u)-(Math.sqrt(1+k*k*u*u)-1)/k)/k;   /* antiderivative of asinh(k u)/k */
function pdF(u,t,a){switch(t){case 1:return pdL(u);case 2:{const v=u+.15*a,av=Math.abs(v);return 1.4*(av-Math.log1p(av))-.09*a*u}
  case 3:{const au=Math.abs(u);return .85*(au<1?u*u*.5:au-.5)}case 4:return -Math.cos(1.3*u)/1.3;
  case 5:{const L=pdL(u);return (1-a)*L+a*(2*Math.sign(u)*L-.6*u)}case 6:{const b=.4*a;return pdL(u+b)-Math.tanh(b)*u}
  case 11:{const b=.08+.06*a,v=u+b;return .95*(Math.sqrt(1+v*v)-b*u/Math.sqrt(1+b*b))}
  case 12:return pdOpF(u);
  case 8:return .62*pdAs(u,2.2);case 9:return .62*(u>=0?pdAs(u,3.2):pdAs(u,1.3));
  default:{const av=Math.abs(2*u);return (av+Math.exp(-av)-1)*.5}}}
/* 8 DIODE: a diode-pair clipper's static curve (~asinh: soft, never flat-tops; Yeh/Paiva-style simplification)
   9 DIODE ASYM: one side clips earlier (single diode vs a pair): even harmonics, germanium-like */
function pdf(u,t,a){switch(t){case 1:return Math.tanh(u);case 2:{const v=u+.15*a;return 1.4*v/(1+Math.abs(v))-.09*a}
  case 3:return .85*Math.max(-1,Math.min(1,u));case 4:return Math.sin(1.3*u);
  case 5:{const v=Math.tanh(u);return v*(1-a)+(Math.abs(v)*2-.6)*a}case 6:{const b=.4*a;return Math.tanh(u+b)-Math.tanh(b)}
  case 11:{const b=.08+.06*a,v=u+b;return .95*(v/Math.sqrt(1+v*v)-b/Math.sqrt(1+b*b))}
  case 12:return pdOpf(u);
  case 8:return .62*Math.asinh(2.2*u)/2.2;case 9:return .62*(u>=0?Math.asinh(3.2*u)/3.2:Math.asinh(1.3*u)/1.3);
  default:{const v=2*u;return Math.sign(v)*(1-Math.exp(-Math.abs(v)))}}}
/* 11 OTA: a linearised transconductance stage (CA3080 / LM13700 with input diodes): an algebraic sigmoid u/sqrt(1+u^2), softer
      than tanh, plus a small input offset (transistor mismatch) that grows with drive = a touch of even harmonics.
   12 OP-AMP: clean up to a rounded clip at the rails (linear to 0.7, a quadratic knee to full scale at 1.3), then slew-rate
      limiting (preOpamp): loud, fast edges are rounded off the way a TL072-class op-amp does when pushed */
const PD_OK=.7;
function pdOpf(u){const a=Math.abs(u),k=PD_OK;if(a<=k)return u;if(a>=2-k)return Math.sign(u);const d=a-k;return Math.sign(u)*(a-d*d/(4*(1-k)))}
function pdOpF(u){const a=Math.abs(u),k=PD_OK,w=4*(1-k);if(a<=k)return .5*u*u;const d=Math.min(a,2-k)-k,F1=.5*k*k+(k*d+.5*d*d)-d*d*d/(3*w);return a>=2-k?F1+(a-(2-k)):F1}
/* op-amp = the static curve (ADAA, own state st[0..1]) then a soft slew limiter (st[2..3]); m = oversampling factor */
function preOpamp(st,ch,x,a,m){const y=preDriveAA(st,ch,x,12,a),mx=(2.6-1.6*a)/m,d=y-st[2+ch],o=st[2+ch]+mx*Math.tanh(d/mx);st[2+ch]=o;return o}
/* x = input at this rate; the result keeps the old dry/wet blend at low amounts (wet = min(1, 3a)) */
function preDriveAA(st,ch,x,t,a){const u=x*(1+a*20),u1=st[ch],d=u-u1;st[ch]=u;
  const y=Math.abs(d)>1e-4?(pdF(u,t,a)-pdF(u1,t,a))/d:pdf(.5*(u+u1),t,a);return x+(y-x)*Math.min(1,a*3)}
/* 10 TRANSFORMER: the core saturates on the lows first (flux follows the integral of the voltage): the signal is split at
   ~150 Hz, the low band is saturated (tanh, ADAA), the highs pass with a little loss. st = [lp L, lp R, adaa L, adaa R] */
function preXfmr(st,ch,x,a,k){st[ch]+=(x-st[ch])*k;const lo=st[ch],hi=x-lo,T=.6/(1+a*3),v=lo/T,v1=st[2+ch],dv=v-v1;st[2+ch]=v;
  const s=T*(Math.abs(dv)>1e-4?(pdL(v)-pdL(v1))/dv:Math.tanh(.5*(v+v1)));return (hi*(1-.25*a)+s*(1+a*.9))*(1+a*1.1)}
function preDrive(x,t,a){if(!t||a<.001)return x;const gd=1+a*20;let y;
  switch(t){case 1:y=ftanh(x*gd);break;case 2:{const v=x*gd+.15*a;y=(v/(1+Math.abs(v)))*1.4-.15*a*.6;break}
    case 3:y=Math.max(-1,Math.min(1,x*gd))*.85;break;case 4:y=Math.sin(x*gd*1.3);break;
    case 5:{const v=ftanh(x*gd);y=v*(1-a)+(Math.abs(v)*2-.6)*a;break}case 6:{const b=.4*a;y=ftanh(x*gd+b)-ftanh(b);break}
    case 8:case 9:case 11:case 12:y=pdf(x*gd,t,a);break;case 10:y=ftanh(x*gd*.5);break;
    default:{const v=x*gd*2;y=Math.sign(v)*(1-Math.exp(-Math.abs(v)))}}
  return x+(y-x)*Math.min(1,a*3)}
/* genetic OSC 1: which band-limited level (128, 64 ... 1 harmonics) keeps the top harmonic under ~0.45 x sample rate */
function genLevelE(f0,rmax,sr){const maxH=.45*sr/Math.max(1,f0*rmax),C=[128,64,32,16,8,4,2,1];for(let L=0;L<8;L++)if(C[L]<=maxH)return L;return 7}
class MutEngine{
  constructor(sr){
    this.sr=sr;this.G={gen:true,cur:null,prev:null,xf:1,lvl:0};this.SP={cur:null,n:8,prev:null,pn:8,xf:1};
    /* MITOSIS: up to 8 cells (copies of the target oscillator), each with its own detune (semitones), pan and level,
       gliding to their targets; and their own phases per oscillator */
    const F8=()=>new Float32Array(8);this.MC={det:F8(),pan:F8(),lvl:F8(),tdet:F8(),tpan:F8(),tlvl:F8(),p1:F8(),p2:F8(),pa:F8(),pb:F8()};this.MC.lvl[0]=this.MC.tlvl[0]=1;this.VI={s:new Float32Array(24),c:new Float32Array(24),I:0,st:0,fp:0,ph:0,so:new Float32Array(3),best:new Float32Array(24),last:new Float32Array(24),
      hb:[new Float32Array(4096),new Float32Array(4096)],hi:0,
      oi:new Float32Array(2),oa:new Float32Array(2),ob:new Float32Array(2),wi:new Float32Array(2),wa:new Float32Array(2),wb:new Float32Array(2),kin:1,kout:1,
      ap:Array.from({length:8},()=>new Float32Array(1024)),api:0,fd:[new Float32Array(16384),new Float32Array(16384)],fdi:0,fdl:new Float32Array(2),sph:0,sxl:0,sxr:0,
      /* NOTE RECORDING for snapshots: every 480 samples (10 ms) while a key is held, the strain as sounding + infection (22 floats),
         up to 4 s. rA = this note, rB = the last finished note. pf/pn = a recording being played back by Hold */
      rA:new Float32Array(24*400),rB:new Float32Array(24*400),rs:12345,qA:new Float64Array(184),qB:new Float64Array(184),qP:new Float64Array(184),qp:false,qn:160,rn:0,ln:0,rk:0,gp:0,pf:null,pn:0,pt:0,pg:0,eb:[new Float32Array(65536),new Float32Array(65536)],ei:0,tk:0,fs:new Float32Array(12),pb:[new Float32Array(4096),new Float32Array(4096)],pi:0,pp2:0,sb:new Float32Array(4),sub:1,bI:0,gw:0,mb:[new Float32Array(4096),new Float32Array(4096)],mi:0,md:100,
      sc:0,sj:0,syc:0,sprev:0,tp:0,td:.5,amp:1,pp:0,psg:1,dc:0,dt:true,q:512,dh:new Float32Array(2),wp:0,wp2:0,wL:1,wR:1,zc:0,zk:0,rl:1};for(let k=0;k<8;k++){this.MC.p1[k]=this.MC.p2[k]=this.MC.pa[k]=k*.137%1}this.ph=[0,0,0,0];this.cr=new Float32Array(4);this.vg=new Float32Array(4).fill(1);this.sc=new Float32Array(4);this.pm=0;this.ps=0;this.p2=0;this.y2=0;this.p3a=0;this.p3b=0;
    this.F1=new MutFilter();this.F2=new MutFilter();this.fcnt=0;
    this.fx1=typeof MutMotion!=='undefined'?new MutMotion(sr):null;this.fx3=typeof MutColour!=='undefined'?new MutColour(sr):null;this.ins=typeof MutInsert!=='undefined'?new MutInsert(sr):null;this.fx2=typeof MutSpace!=='undefined'?new MutSpace(sr):null;
    this.hl=0;this.hr=0;this.hc=0;this.dcx=[0,0];this.dcy=[0,0];
    this.env=0;this.stage=0;this.fenv=0;this.fstage=0;this.fka=0;this.fkd=0;this.fkr=0;this.g=0;this.gate=0;this.o=[0,0,0];
    this.t={freq:110,wave:.4,morph:.2,mutate:.15,fm:.08,fold:.1,cutoff:.4,res:.35,envFilt:.3,spread:.32,sub:.5,drive:.35,crush:0,level:.7,
      o1lvl:.8,o2lvl:0,o3lvl:0,o2wave:.4,o2tune:0,xamt:.3,o3a:.2,o3b:.6,o3amt:.4,o3tune:0,cutoff2:.6,res2:.2,env2:0,fmorph:0,pdrive:0,
      fx3mix:0,fx3rate:.3,fx3depth:.5,fx3fb:.2,fx3tone:.5,fx3width:.7,insamt:.5,insfreq:.5,insfb:.3,
      fx1mix:0,fx1time:.4,fx1fb:.4,fx1tone:.3,fx1mod:.3,fx1width:.5,fx2mix:0,fx2time:.5,fx2fb:.6,fx2warp:.6,fx2dens:.7,fx2mod:.3,fx2tone:0};
    this.d={warp:1,fmRatio:1,ftype:1,dtype:0,subType:0,subRoute:1,vca:0,atk:.005,dec:.25,sus:.7,rel:.3,
      /* FILTER ENVELOPE: its own ADSR, drives both filters' Env amt (bipolar) */fatk:.005,fdec:.25,fsus:.7,frel:.3,xmode:0,o3mod:0,o3ratio:1,utMask:0,ftype2:0,froute:0,pdtype:1,fx1type:0,fx1sync:0,fx3type:0,fx3sync:0,instype:0,fx2mode:0,fx2sync:0,fx2freeze:0,bpm:170,gon:0,
      /* chords (worked out at control rate): cn voices, cs0-3 semitones from the root, bass note, Osc 2/3 offset, strum */
      cn:0,cs0:0,cs1:0,cs2:0,cs3:0,bon:0,bsemi:0,boct:1,o23s:0,strum:0,sdir:0,
      /* SPLICE mutator: on, wet mix, edge smoothing (the slice pattern itself arrives as spat) */
      son:0,smix:1,ssm:.3,
      /* genetic: how long each new generation takes to fade in (s) */
      gxt:.04,
      /* which oscillator each mutator works on: 0 Osc 1, 1 Osc 2, 2 Osc 3 (Wave A) */
      gtgt:0,stgt:0,
      /* mitosis: on, target oscillator, glide time (s) */
      mon:0,mtgt:0,mgl:.15,
      /* virus: on, target, source (the carrier), incubation (s, how fast it spreads), recovery (s; 30+ = chronic, never recovers) */
      von:0,vtgt:0,vsrc:1,vinc:.3,vrec:1.5,
      /* virus HOLD (a snapshot): the strain stays and the infection sits at the strain's peak value, no spreading or recovery */
      vhold:0,
      /* virus outbreak: course 0 Normal 1 Relapse 2 Waves 3 Seizure, pace (Hz, waves/seizures), wander (stereo 0..1), mix (dry..infected) */
      vcourse:0,vpace:.5,vwand:0,vmix:1,
      /* lab: feed (Metal resonator feedback), dirt (saturation on the infected sound) */
      vfeed:.5,vdirt:0,
      /* v1.0: INFECT = how strongly you hear the disease (a playable / CV-able macro), 0..1 */
      vinf:1,
      /* v1.1 TONE: soften in (low-pass before the virus), soften out (2-pole low-pass after it), harmonic lock (ring/phase/tumor at a whole-number
         multiple of the target's pitch = no clangy, buzzy in-between partials). SPACE: a diffuse stereo delay space after the virus (Vhikk-style) */
      vsin:0,vsout:.35,vharm:1,vspace:.25,vssize:.5,vsfb:.6,vsdrift:.3,
      /* v2 SPECTRAL INFECTION: mode (12 = Classic v1), virus DNA, clusters (position, width, resonance, motion), protect, smooth, damping, spread, coherence, feed */
      ghold:0,
      /* SPORES (mutator 5): on, target, mix, grain sync (0 free, else grains per beat), dormant (buffer stops recording) */
      spon:0,sptgt:0,spmix:.6,spsync:0,spdorm:0,spsm:0,
      /* spores v2: place (0 in the oscillator, 1 FX after the VCA), tail, feedback, window, spray, chord, position, scan, tone, lofi, duck */
      spplace:0,sptail:0,sptenv:0,
      /* SWARM (mutator 6): on, target, mix, warp (-1 phase mod … 0 … +1 exponential FM), chaos (self-modulation + drift), ring, glide (s) */
      /* ORGANIC WAVE DNA (Osc 1 + Osc 2): dna 1 = band-limited tables (0 = the classic per-sample maths), soft (A(n)/n^alpha),
         warm (tilt + low-mid), oe (-1 odd-only … +1 even-only removal), fund (fundamental boost), top (upper harmonic limit,
         1 = none), round (edge rounding), vint (asymmetry + soft saturation), drift (correlated pitch drift), wand (phase wander) */
      dna:1,dq:2,dmorph:0,dtame:0,dfocus:.5,dsoft:0,dwarm:0,doe:0,dfund:0,dtop:1,dround:0,dvint:0,ddrift:0,dwand:0,
      swon:0,swtgt:0,swmix:.8,swwarp:0,swchaos:.2,swring:0,swgl:.08,spfb:0,spwin:0,spspray:0,spchord:0,sppos:0,spscan:0,sptone:.5,splofi:0,spduck:0,
      vmode:0,vdna:4,vpos:.45,vwid:.4,vres:.5,vmot:.35,vprot:.8,vsmo:.75,vdamp:.5,vspr:.3,vcoh:.9,vfbk:.05};this.Ts=[null,null,null,null];
    this.c=Object.assign({},this.t);this.keys=Object.keys(this.t).filter(k=>!k.startsWith('fx'));this.fxk=Object.keys(this.t).filter(k=>k.startsWith('fx'));this.ka=0;this.kd=0;this.kr=0;this.vsw=0;this.gqA=new Float64Array(184);this.gqP=new Float64Array(184);this.gqp=false;this.gqn=160;this.vsInit();this.spInit();this.swInit();this.otInit();this.coefs();}
  set(o){/* GENETIC snapshot phases: put back at each key press while a Genetic snapshot is held */
    if(o.gph!==undefined){this.gqp=!!(o.gph&&o.gph.length>=160);if(this.gqp){this.gqn=Math.min(184,o.gph.length);for(let k=0;k<this.gqn;k++)this.gqP[k]=isFinite(o.gph[k])?o.gph[k]:0}return}
    if(o.swg){const W=this.SW,a=o.swg;for(let k=0;k<8;k++){const b=k*5;W.tr[k]=isFinite(a[b])?a[b]:1;W.tl[k]=isFinite(a[b+1])?a[b+1]:0;W.tp[k]=isFinite(a[b+2])?a[b+2]:0;W.tw[k]=isFinite(a[b+3])?a[b+3]:0;W.src[k]=Math.max(0,Math.min(7,a[b+4]|0))}if(!W.init){W.init=true;for(let k=0;k<8;k++){W.r[k]=W.tr[k];W.l[k]=W.tl[k];W.p[k]=W.tp[k];W.w[k]=W.tw[k]}}return}
    if(o.spg){const S=this.SO,a=o.spg;for(let k=0;k<10;k++)S.gt[k]=isFinite(a[k])?a[k]:0;if(S.gt[9]!==S.gen){S.gen=S.gt[9];S.aset=true}return}
    if(o.vstr){const V=this.VI;V.s.fill(0);const a=o.vstr;for(let k=0;k<Math.min(24,a.length);k++)V.s[k]=isFinite(a[k])?a[k]:0;V.st=1;V.rl=1;return}
    /* SCAN: a new strain to glide to WITHOUT restarting the infection (scanning through strains) */
    if(o.vplay!==undefined){const V=this.VI,a=o.vplay;V.qp=!!(o.vph&&o.vph.length>=160);if(V.qp){V.qn=Math.min(184,o.vph.length);for(let k=0;k<V.qn;k++)V.qP[k]=isFinite(o.vph[k])?o.vph[k]:0}if(a&&a.length>=24){V.pf=Float32Array.from(a,x=>isFinite(x)?x:0);V.pn=Math.floor(a.length/24)}else{V.pf=null;V.pn=0}V.pt=1e9;return}
    if(o.vsc){const V=this.VI,pk=V.s[7],a=o.vsc;for(let k=0;k<Math.min(24,a.length);k++)if(k!==7)V.s[k]=isFinite(a[k])?a[k]:0;V.s[7]=pk;return}if(o.mcell){const M=this.MC,a=o.mcell;for(let k=0;k<8;k++){M.tdet[k]=a[k];M.tpan[k]=a[8+k];M.tlvl[k]=a[16+k]}return}if(o.spat){const P=this.SP;P.prev=P.cur||o.spat;P.pn=P.cur?P.n:(o.sn|0);P.cur=o.spat;P.n=Math.max(1,o.sn|0);P.xf=P.prev===P.cur?1:0;return}if(o.gtab){const G=this.G;
    /* a new generation while the last one is still fading in: start from what is actually sounding (a mix), so long
       Smooth times glide on without jumping. Two preallocated buffers, used in turn (no allocation in the audio loop) */
    if(G.cur&&G.prev&&G.xf<1&&G.cur!==o.gtab){if(!G.mb)G.mb=[new Float32Array(G.cur.length),new Float32Array(G.cur.length)];G.mi=(G.mi|0)^1;const m=G.mb[G.mi],a=G.prev,b=G.cur,x=G.xf;
      if(m.length===b.length&&a.length===b.length){for(let i=0;i<m.length;i++)m[i]=a[i]+(b[i]-a[i])*x;G.prev=m}else G.prev=G.cur}
    else G.prev=G.cur||o.gtab;
    G.cur=o.gtab;G.xf=G.cur===G.prev?1:0;return}if(o.table){this.Ts[o.slot|0]={data:o.table,nf:o.frames};return}for(const k in o){const v=o[k];if(typeof v!=='number'||!isFinite(v))continue;/* never let a bad value in */if(k==='gate')this.gate=v;else if(k in this.d)this.d[k]=v;else if(k in this.t)this.t[k]=v}this.coefs()}
  coefs(){const sr=this.sr,d=this.d;this.ka=1-Math.exp(-1.47/(Math.max(d.atk,.001)*sr));this.kd=1-Math.exp(-4.6/(Math.max(d.dec,.005)*sr));this.kr=1-Math.exp(-4.6/(Math.max(d.rel,.005)*sr));
    this.fka=1-Math.exp(-1.47/(Math.max(d.fatk,.001)*sr));this.fkd=1-Math.exp(-4.6/(Math.max(d.fdec,.005)*sr));this.fkr=1-Math.exp(-4.6/(Math.max(d.frel,.005)*sr))}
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
  v1(p,c,d,T,vi){const y=this.spl(p,this.d.dna>.5&&this.OT.has[0]?q=>this.otRead(0,q+(vi!==undefined?this.OT.wo[vi]:0)):q=>MutEngine.voice(q,c,d,T),0);return this.vsw&&this.vtI===0?y+(this.vtab(p)-y)*this.vsw:y}
  /* drive curves f and their antiderivatives F for ADAA. 0 tanh, 1 hard clip x0.85, 2 sine fold, 3 asymmetric tanh */
  static dF(u,t,b){if(t===0){const a=Math.abs(u);return a+Math.log1p(Math.exp(-2*a))-.6931471806}if(t===1){const a=Math.abs(u);return .85*(a<=1?u*u*.5:a-.5)}
    if(t===2)return -Math.cos(1.2*u)/1.2;const a=Math.abs(u+b);return a+Math.log1p(Math.exp(-2*a))-.6931471806-Math.tanh(b)*u}
  static df(u,t,b){return t===0?Math.tanh(u):t===1?Math.max(-1,Math.min(1,u))*.85:t===2?Math.sin(1.2*u):Math.tanh(u+b)-Math.tanh(b)}
  /* 2x OVERSAMPLING around the drive (Clean engine): a 31-tap Kaiser-windowed halfband FIR up, the ADAA curve at 96 kHz, the same
     FIR down. New harmonics above the original Nyquist land in the gap the down-filter removes. ~30 multiply-adds a channel a sample. */
  /* M x OVERSAMPLING (2, 4 or 8 by Quality): polyphase Kaiser FIR up (16 taps per phase), the ADAA curve at M x the rate, the same
     FIR down. Cost per channel ~ 16*M + 16*M multiply-adds a sample. */
  osN(ch,x,gd,t,b,M){const K=this.OSF||(this.OSF={});const H=K[M]||(K[M]=MutEngine.osInit(M)),h=H.h,n=h.length,X=H.x[ch],U=H.u[ch];
    H.xi[ch]=(H.xi[ch]+1)&31;X[H.xi[ch]]=x;const P=n/M;
    for(let j=0;j<M;j++){let y=0;for(let q=0;q<P;q++)y+=h[j+q*M]*X[(H.xi[ch]-q)&31];y*=M;
      const z=this.adaa(ch,y*gd,t,b);H.ui[ch]=(H.ui[ch]+1)&255;U[H.ui[ch]]=z}
    let y=0;for(let i=0;i<n;i++)y+=h[i]*U[(H.ui[ch]-i)&255];return y}
  /* pre-drive: ADAA inside the same polyphase Kaiser oversampler as the output drive, but with its own state */
  pdOS(ch,x,t,a,M){const X4=this.pdX||(this.pdX=new Float64Array(4)),kx=1-Math.exp(-6.283185307*150/(this.sr*Math.max(1,M)));
    if(t===12){if(!this.pdO)this.pdO=new Float64Array(4);if(M>1&&M<4)M=4}   /* op-amp: its slew limiter needs at least 4x (Standard and up) */if(M<=1){if(t===10)return preXfmr(X4,ch,x,a,kx);if(t===12)return preOpamp(this.pdO,ch,x,a,1);const P=this.pdS||(this.pdS=new Float64Array(2));return preDriveAA(P,ch,x,t,a)}
    const K=this.PDF||(this.PDF={});const H=K[M]||(K[M]=MutEngine.osInit(M)),h=H.h,n=h.length,X=H.x[ch],U=H.u[ch],P=this.pdS2||(this.pdS2=new Float64Array(2));
    H.xi[ch]=(H.xi[ch]+1)&31;X[H.xi[ch]]=x;const Q=n/M;
    for(let j=0;j<M;j++){let y=0;for(let q=0;q<Q;q++)y+=h[j+q*M]*X[(H.xi[ch]-q)&31];H.ui[ch]=(H.ui[ch]+1)&255;U[H.ui[ch]]=t===10?preXfmr(X4,ch,y*M,a,kx):t===12?preOpamp(this.pdO,ch,y*M,a,M):preDriveAA(P,ch,y*M,t,a)}
    let y=0;for(let i=0;i<n;i++)y+=h[i]*U[(H.ui[ch]-i)&255];return y}
  static osInit(M){const n=16*M,c=(n-1)/2,h=new Float64Array(n),fc=.45/M,be=8,I0=x=>{let s=1,t=1;for(let k=1;k<30;k++){t*=(x/2/k)*(x/2/k);s+=t}return s};let sm=0;
    for(let i=0;i<n;i++){const m=i-c,sinc=Math.abs(m)<1e-9?2*fc:Math.sin(2*Math.PI*fc*m)/(Math.PI*m),r=m/c,w=I0(be*Math.sqrt(Math.max(0,1-r*r)))/I0(be);h[i]=sinc*w;sm+=h[i]}
    for(let i=0;i<n;i++)h[i]/=sm;return{h,x:[new Float64Array(32),new Float64Array(32)],u:[new Float64Array(256),new Float64Array(256)],xi:[0,0],ui:[0,0]}}
  os2(ch,x,gd,t,b){const H=this.HB||(this.HB=MutEngine.hbInit());const U=H.u[ch],D=H.dn[ch],h=H.h,n=h.length,M=n-1;
    /* up: zero-stuff x, 0 */const run=(B,v)=>{H.ui[ch]=(H.ui[ch]+1)&63;B[H.ui[ch]]=v;let y=0;for(let j=0;j<n;j++)y+=h[j]*B[(H.ui[ch]-j)&63];return 2*y};
    const a=run(U,x),bb=run(U,0);
    const ya=this.adaa(ch,a*gd,t,b),yb=this.adaa(ch,bb*gd,t,b);
    /* down: filter, keep every other */H.di[ch]=(H.di[ch]+1)&63;D[H.di[ch]]=ya;H.di[ch]=(H.di[ch]+1)&63;D[H.di[ch]]=yb;let y=0;for(let j=0;j<n;j++)y+=h[j]*D[(H.di[ch]-j)&63];return y}
  static hbInit(){const n=31,c=(n-1)/2,h=new Float64Array(n),be=7,I0=x=>{let s=1,t=1;for(let k=1;k<25;k++){t*=(x/2/k)*(x/2/k);s+=t}return s};let sm=0;
    for(let i=0;i<n;i++){const m=i-c,sinc=m===0?.5:Math.sin(Math.PI*m/2)/(Math.PI*m),r=m/c,w=I0(be*Math.sqrt(Math.max(0,1-r*r)))/I0(be);h[i]=sinc*w;sm+=h[i]}
    for(let i=0;i<n;i++)h[i]/=sm;return{h,u:[new Float64Array(64),new Float64Array(64)],dn:[new Float64Array(64),new Float64Array(64)],ui:[0,0],di:[0,0]}}
  adaa(ch,u,t,b){const A=this.AD||(this.AD={u:[0,0],F:[0,0],t:-1,b:0});if(t!==A.t||Math.abs(b-A.b)>1e-3){A.t=t;A.b=b;A.u[0]=A.u[1]=u;A.F[0]=A.F[1]=MutEngine.dF(u,t,b)}
    const u1=A.u[ch],F=MutEngine.dF(u,t,b),du=u-u1;const y=Math.abs(du)>1e-5?(F-A.F[ch])/du:MutEngine.df((u+u1)*.5,t,b);A.u[ch]=u;A.F[ch]=F;return y}
  o2r(q,c,T2){return this.d.dna>.5&&this.OT.has[1]?this.otRead(1,q):MutEngine.shapeX(q,c.o2wave,T2)}
  /* MITOSIS: glide every cell towards its target (once per sample) */
  /* VIRUS: the source oscillator's own wave, read at the TARGET's phase (so its harmonics carry over at the target's pitch) */
  /* ...but the TARGET's own controls still play it: the source's table is read at the target's wave position, and on Osc 1
     the target's Warp/Morph, Mutate and Fold are applied too. So knobs and modulation keep working while infected (and
     while a snapshot is held), with the source's harmonics underneath */
  vSrc(k,q,c,d,T1,T2,T3,T3b,m3){q-=Math.floor(q);const tg=this.vtI;let ph=q;
    if(tg===0){ph=MutEngine.warp(q,d.warp,c.morph);if(ph<0)return 0}
    const tw=tg===0?c.wave:tg===1?c.o2wave:c.o3a;let y;
    if(k===0)y=MutEngine.shapeX(ph,tw,T1);
    else if(k===1)y=MutEngine.shapeX(ph,tw,T2);
    else{const s0=c.o3a;c.o3a=tw;y=MutEngine.osc3(ph,this.p3b,c,m3,T3,T3b);c.o3a=s0}
    if(tg===0){const th=6.283185307*ph,m=c.mutate;y=y*(1-m*.66)+m*(.55*Math.sin(3*th)+.35*Math.sin(7*th)+.2*Math.sin(11*th));
      if(c.fold>.001)y=Math.sin(y*(1+c.fold*5)*1.570796327);if(d.warp===3)y*=1-c.morph+c.morph*Math.sin(3.141592654*q)}
    return y}
  /* infected output: the target's wave turns towards the source's (SHAPE), then the source ring-modulates it (RING) */
  /* strain (16): 0 shape 1 ring 2 phase 3 pitch 4 interval 5 fever 6 fever rate 7 peak | 8 rot 9 tumor 10 sync 11 spores
     12 spore rate 13 parasite 14 tremor 15 tremor rate. ch = 0 left / 1 right (Wander infects the two sides differently) */
  vMix(y,sv,I,ch){const V=this.VI,C=V.c,src=V.rsin||0,y0=y;if(this.d.vsin>.01){V.oi[ch]+=(y-V.oi[ch])*V.kin;y=V.oi[ch]}   /* SOFTEN IN */   /* sine at the source's pitch: clean bells, no crackle from saw edges */I*=ch?V.wR:V.wL;if(I>1)I=1;const dry=y,sh=I*C[0],rg=I*C[1];
    if(sh>.0005)y+=(sv-y)*sh;                                   /* SHAPE: becomes the source's wave */
    if(rg>.0005)y*=1-rg+rg*1.6*src;                             /* RING: ring-modulated by the source */
    const fo=I*C[9];if(fo>.002)y=Math.sin(y*(1+fo*(5+4*src))*1.570796327);   /* TUMOR: wavefolding that swells with the source */
    const pa=I*C[13];if(pa>.002)y*=1-pa+pa*V.psg;               /* PARASITE: every other cycle flipped = an octave-down growl */
    if(I*C[8]>.002){if(V.dt)V.dh[ch]=Math.round(y*V.q)/V.q;y=V.dh[ch]}   /* ROT: fewer bits, lower sample rate */
    const me=I*C[16];if(me>.002){/* METAL: a short feedback resonator inside the infection (metallic, ringing, Vhikk-style) */
      const B=V.mb[ch],D=V.md,i0=Math.floor(D),fr=D-i0,ra=B[(V.mi-i0)&4095],rd=ra+(B[(V.mi-i0-1)&4095]-ra)*fr,o=y+(.5+.38*this.d.vfeed)*rd;
      B[V.mi]=o>1.5||o<-1.5?Math.tanh(o/1.5)*1.5:o;y+=(o*.55-y)*me}
    const dr=this.d.vdirt*I;if(dr>.002)y=Math.tanh(y*(1+dr*7))/Math.tanh(1+dr*2);   /* DIRT: saturation on the infected sound */
    y*=V.amp;                                                   /* TREMOR: chopped on and off */
    if(this.d.vsout>.01){V.oa[ch]+=(y-V.oa[ch])*V.kout;V.ob[ch]+=(V.oa[ch]-V.ob[ch])*V.kout;y=V.ob[ch]}   /* SOFTEN OUT */
    const w=this.d.vmix*Math.min(1,I*4);return y0+(y-y0)*w}
  /* ===== VIRUS v2: SPECTRAL INFECTION (written for the v2 overhaul) =====
     Every 512 samples the target oscillator's cycle (HOST DNA) and the virus (VIRUS DNA: another oscillator or a built-in
     spectrum) are analysed into 64 harmonics. A per-harmonic INFECTION MASK = infection level x protected regions (fundamental
     and low harmonics kept, mids infected, top suppressed) x up to 3 moving resonant CLUSTERS x Spread, smoothed across
     neighbouring harmonics, moves the chosen harmonics from the host towards what the MODE makes of them. Phases stay the
     host's (coherent) unless Coherence is lowered. The result is limited per harmonic, damped at the top, band-limited for the
     pitch (nothing above Nyquist = no aliasing), level-matched to the host, written to a 2048-sample table and crossfaded in
     over the next 512 samples, so nothing steps or clicks. Infection changes the character; it doesn't pile on more harmonics.
     At zero infection the table is simply the host, band-limited. */
  vsInit(){const F=n=>new Float32Array(n),S={cs:F(256),sn:F(256),st:F(2048),x:F(256),hA:F(66),hP:F(66),vA:F(66),vP:F(66),X:F(66),XP:F(66),m:F(66),
      G:F(66),dist:F(66),lh:F(66),bl:F(66),cur:F(66),cph:F(66),prev:F(66),dm:F(66),dust:F(66),dtg:F(66),rnd:F(66),ea:F(66),eb:F(66),tmp:F(66),sa:F(17),cc:F(3),cl:F(4),
      T:[F(2049),F(2049)],U:[F(2049),F(2049)],ti:0,xf:1,cnt:1e9,hop:512,g:1,nt:0,gp:0,pu:0,sf:0,lp:0,rs:4242,dk:0,dna:[]};
    for(let i=0;i<256;i++){S.cs[i]=Math.cos(6.283185307*i/256);S.sn[i]=Math.sin(6.283185307*i/256)}
    for(let i=0;i<2048;i++)S.st[i]=Math.sin(6.283185307*i/2048);
    for(let h=1;h<=64;h++)S.lh[h]=Math.log2(h);
    const FIB={1:1,3:.45,5:.2,8:.6,13:.45,21:.32,34:.22,55:.12},gs=(x,c,w)=>Math.exp(-((x-c)/w)*((x-c)/w));
    for(let n=0;n<8;n++){const D=F(66);for(let h=1;h<=64;h++){const lh=S.lh[h];
      D[h]=n===2?(h&1?1/h:.03/h)                                                    /* HOLLOW: odd harmonics */
        :n===3?(FIB[h]||0)+.06/h                                                     /* BELL: Fibonacci partials */
        :n===4?Math.pow(h,-.8)*(.25+2*gs(lh,1.7,.38)+1.3*gs(lh,3.4,.42))            /* VOCAL: two formant humps */
        :n===5?(h<4?.25/h:.9*gs(lh,3.6,.55)*Math.pow(h,-.2))                         /* GLASS: high partials, weak body */
        :n===6?Math.pow(h,-.7)*(h&1?1:1.7)*(.3+1.6*gs(lh,2.5,1.1)):0}               /* GROWL: dense even-heavy mids */
      S.dna[n]=D}
    this.SV=S}
  /* one cycle of oscillator k, Splice included (so a Virus v2 target that is also spliced keeps its slices) */
  vsOsc(k,p,c,d,T1,T2,T3,T3b,m3){return this.spl(p,q=>k===0?MutEngine.voice(q,c,d,T1):k===1?MutEngine.shapeX(q,c.o2wave,T2):MutEngine.osc3(q,this.p3b,c,m3,T3,T3b),k)}
  /* 256-point analysis of one cycle into 64 harmonics: amplitude and phase (x = sum A sin(2 pi h p + P)) */
  vsAna(k,A,P,c,d,T1,T2,T3,T3b,m3){const S=this.SV,x=S.x,cs=S.cs,sn=S.sn;for(let i=0;i<256;i++){const y=this.vsOsc(k,i/256,c,d,T1,T2,T3,T3b,m3);x[i]=y===y?Math.max(-4,Math.min(4,y)):0}
    for(let h=1;h<=64;h++){let re=0,im=0;for(let i=0;i<256;i++){const j=(h*i)&255;re+=x[i]*cs[j];im+=x[i]*sn[j]}A[h]=Math.sqrt(re*re+im*im)/128;P[h]=Math.atan2(re,im)}}
  /* read the infected table at phase p (crossfading from the previous table) */
  vtab(p){p-=Math.floor(p);const S=this.SV,x=p*2048,i=x|0,f=x-i,N=S.T[S.ti],n=N[i]+(N[i+1]-N[i])*f;if(S.xf>=1)return n;const O=S.T[S.ti^1],o=O[i]+(O[i+1]-O[i])*f;return o+(n-o)*S.xf}
  /* the subharmonic table: two cycles long, read at half the target's phase speed */
  vsubR(p){const S=this.SV,x=p*2048,i=(x|0)&2047,f=x-Math.floor(x),N=S.U[S.ti],n=N[i]+(N[i+1]-N[i])*f;if(S.xf>=1)return n;const O=S.U[S.ti^1],o=O[i]+(O[i+1]-O[i])*f;return o+(n-o)*S.xf}
  /* one spectral update. ft = the target's pitch (Hz), top = the highest pitch ratio its voices/FM reach (for band-limiting) */
  vsUpdate(ft,top,vI,c,d,T1,T2,T3,T3b,m3){
    const S=this.SV,sr=this.sr,C=this.VI.c,A=S.hA,P=S.hP,B=S.vA,Q=S.vP,X=S.X,XP=S.XP,M=S.m,LH=S.lh,G=S.G,vt=this.vtI,mode=Math.min(11,d.vmode|0),dt=S.hop/sr;
    const g=this.gate>.5;if(g&&!S.gp){/* a key press: the note clock, cluster motion and the per-note random DNA start again (repeatable) */
      S.nt=0;S.cl[0]=0;S.cl[1]=.25;S.cl[2]=.5;S.cl[3]=.75;S.pu=0;S.dm.fill(0);S.dust.fill(0);S.dk=0;
      let rs=(Math.floor((C[10]>0?C[10]:.5)*99991)|0)+7;for(let h=1;h<=64;h++){rs=(Math.imul(rs,1664525)+1013904223)>>>0;S.rnd[h]=(.15+.85*rs/4294967296)/Math.pow(h,.6)}S.rs=rs}
    S.gp=g;S.nt+=dt;
    const vr=k=>C[k]>.001?(C[k]-.5)*2:0;   /* this note's Variation, -1..1 (0 = the same every note) */
    const mot=d.vmot,res=d.vres,wid=d.vwid,prot=d.vprot,smo=d.vsmo,damp=d.vdamp,spr=d.vspr,coh=d.vcoh;
    for(let j=0;j<4;j++){S.cl[j]+=dt*(.04+mot*mot*3.5)*(1+.37*j)*(1+.3*vr(6));S.cl[j]-=Math.floor(S.cl[j])}
    /* HOST DNA */
    this.vsAna(vt,A,P,c,d,T1,T2,T3,T3b,m3);
    let EA=0;for(let h=1;h<=64;h++)EA+=A[h]*A[h];
    let Amax=1e-6;for(let h=1;h<=64;h++)if(A[h]>Amax)Amax=A[h];
    /* VIRUS DNA, scaled to the host's energy */
    const dn=d.vdna|0;
    if(dn<2){let k=dn===0?1:2;if(k===vt)k=0;this.vsAna(k,B,Q,c,d,T1,T2,T3,T3b,m3)}
    else{const D=dn===7?S.rnd:S.dna[dn];for(let h=1;h<=64;h++){B[h]=D[h];Q[h]=0}}
    {let EB=0;for(let h=1;h<=64;h++)EB+=B[h]*B[h];const k=EB>1e-9?Math.sqrt(EA/EB):0;for(let h=1;h<=64;h++)B[h]*=k}
    /* a harmonic the host doesn't have has no real phase (analysis noise would jitter it every update = roughness): take the virus's, or 0 */
    {let Bm=1e-9;for(let h=1;h<=64;h++)if(B[h]>Bm)Bm=B[h];for(let h=1;h<=64;h++){if(B[h]<Bm*1e-3)Q[h]=0;if(A[h]<Amax*1e-3)P[h]=Q[h]}}
    /* FEED (after the phases are settled) */
    {const fb=Math.min(.85,d.vfbk*.85);if(fb>.002){for(let h=1;h<=64;h++)A[h]+=(S.prev[h]-A[h])*fb;Amax=1e-6;for(let h=1;h<=64;h++)if(A[h]>Amax)Amax=A[h]}}
    /* CLUSTERS: 3 resonant regions, positions in octaves above the fundamental (0..6) */
    let pulse=1,shift=0;
    if(mode===7){/* PULSE: the infection arrives in tempo-synced waves, each wave at the next cluster position */
      const DIV=[1,2,3,4,6,8],rate=(d.bpm||120)/60*DIV[Math.min(5,Math.floor(mot*6))];S.pu+=rate*dt;const ph=S.pu-Math.floor(S.pu),st=Math.floor(S.pu)&3;
      const e=Math.sin(3.141592654*Math.min(1,ph/.7));pulse=.12+.88*e*e;const PAT=[0,.9,-.5,1.4];shift=PAT[(st+Math.floor((C[9]>0?C[9]:.5)*4))&3]*(.6+.4*Math.abs(vr(9)))}
    const bloom=Math.min(1,S.nt/(.3+(d.vinc||.3)*2));if(mode===9)shift=bloom*1.3;   /* ADAPTIVE: blooms upwards while the key is held */
    const sig=(.12+wid*1.1)*(1-res*.45),kd=1/(2*sig*sig),cw=[1,.7,.5];
    for(let j=0;j<3;j++){const mv=mode===7||mode===2?0:mot*1.1*Math.sin(6.283185307*S.cl[j]);S.cc[j]=Math.max(0,Math.min(6.2,.6+d.vpos*4.6+(j-1)*.95+vr(j)*.7+mv+shift))}
    /* INFECTION MASK */
    const FO=[.35,.3,0,0,0,.2,.4,0,.3,.2,0,.3][mode];
    for(let h=1;h<=64;h++){const lh=LH[h];let gg=0,dm=9;
      for(let j=0;j<3;j++){const e=lh-S.cc[j];gg+=cw[j]*Math.exp(-e*e*kd);const a=e<0?-e:e;if(a<dm)dm=a}
      G[h]=Math.min(1.5,gg);S.dist[h]=dm;
      const rd=Math.exp(-((lh-3.6)/1.55)*((lh-3.6)/1.55)),R=h===1?Math.max(0,1-prot*2.5):1+(rd-1)*prot;
      const pr=Math.max(0,Math.min(1,vI*(1+3*spr)-dm*.5*spr)),pg=pr*pr*(3-2*pr);   /* SPREAD: starts at the clusters, spreads outwards */
      M[h]=pg*R*(1+(Math.min(1,gg)-1)*FO)*pulse}
    if(mode===6)for(let h=1;h<=64;h++){/* DORMANT: each harmonic catches it slowly, the far ones last */const tau=(.8+(d.vinc||.3)*3)*(1+4*S.dist[h]);S.dm[h]+=(M[h]-S.dm[h])*Math.min(1,dt/tau);M[h]=S.dm[h]}
    if(mode===9){const kf=Math.max(.4,Math.min(1.3,Math.sqrt(130/Math.max(20,ft))));for(let h=1;h<=64;h++)M[h]*=Math.min(1,bloom*kf)}
    for(let pass=0,np=1+Math.round(smo*5);pass<np;pass++){/* SPECTRAL SMOOTH */let pv=M[1];for(let h=2;h<64;h++){const cu=M[h];M[h]=.25*pv+.5*cu+.25*M[h+1];pv=cu}}
    /* MODES: what the infection turns each harmonic into */
    const kres=.1+.3*(1-res),gres=1+res*4;
    if(mode===1){/* envelopes for Parasitic */const ea=S.ea,eb=S.eb;for(let h=1;h<=64;h++){ea[h]=A[h];eb[h]=B[h]}ea[65]=ea[64];eb[65]=eb[64];
      for(let p=0;p<6;p++){let pa=ea[1],pb=eb[1];for(let h=2;h<64;h++){const ca=ea[h],cb=eb[h];ea[h]=.25*pa+.5*ca+.25*ea[h+1];eb[h]=.25*pb+.5*cb+.25*eb[h+1];pa=ca;pb=cb}}}
    if(mode===11){/* AGGRESSIVE: host x virus spectral convolution (= what multiplying the two waves does, ring-mod style) kept harmonic and energy-matched */let EY=0;const Y=S.tmp;
      for(let h=1;h<=64;h++){let y=0;for(let a=1,n=Math.min(h-1,32);a<=n;a++)y+=A[a]*B[h-a];for(let a=1,n=Math.min(64-h,32);a<=n;a++)y+=A[a]*B[a+h]+B[a]*A[a+h];Y[h]=y;EY+=y*y}
      const k=EY>1e-12?Math.sqrt(EA/EY):0;for(let h=1;h<=64;h++)Y[h]*=k}
    if(mode===10){S.dk+=dt;if(S.dk>.09){S.dk=0;for(let h=1;h<=64;h++){S.rs=(Math.imul(S.rs,1664525)+1013904223)>>>0;S.dtg[h]=S.rs/4294967296}}for(let h=1;h<=64;h++)S.dust[h]+=(S.dtg[h]-S.dust[h])*.12}
    let F0=0,F1=0,F2=0,bw=.1;
    if(mode===2){/* FORMANT: vowel formants at fixed frequencies in Hz (A E I O U), Position picks the vowel */const VW=[[800,1150,2900],[400,1600,2700],[300,2300,3000],[450,800,2830],[325,700,2530]];
      let v=d.vpos*4+vr(8)*1.2+mot*1.5*Math.sin(6.283185307*S.cl[0]);v=Math.max(0,Math.min(4,v));const i=Math.min(3,Math.floor(v)),f=v-i,L=(a,b)=>Math.exp(Math.log(a)+(Math.log(b)-Math.log(a))*f);
      F0=L(VW[i][0],VW[i+1][0]);F1=L(VW[i][1],VW[i+1][1]);F2=L(VW[i][2],VW[i+1][2]);bw=.07+wid*.4}
    for(let h=1;h<=64;h++){const a=A[h],b=B[h],lh=LH[h];let x=a;XP[h]=P[h];
      switch(mode){
        case 0:case 6:{const sa=Math.sqrt(a),sb=Math.sqrt(b),q=sa+(sb-sa)*.9;x=q*q;break}                  /* SYMBIOTIC / DORMANT */
        case 1:{const w=lh+.9*Math.sin(6.283185307*S.cl[0])*(.4+mot),hw=Math.max(1,Math.min(64,Math.pow(2,w))),i=Math.floor(hw),f=hw-i,e=S.eb[i]+(S.eb[Math.min(64,i+1)]-S.eb[i])*f;
          x=a*Math.pow((e+1e-4)/(S.ea[h]+1e-4),1.4)+.2*b;break}                                                    /* PARASITIC: the host wears the virus's spectral shape */
        case 2:{const fh=h*ft,z=(F,k)=>{const o=Math.log2(fh/F)/bw;return k*Math.exp(-.5*o*o)};x=(a*.75+b*.25)*(.08+.22*(1-res)+(1+res*2.5)*(z(F0,1)+z(F1,.7)+z(F2,.35)));break}
        case 3:case 7:x=(a*.75+b*.25)*(kres+gres*G[h]);break;                                                      /* RESONANT / PULSE */
        case 4:x=a+(b-a)*.3;break;                                                                                  /* SUBHARMONIC (subs below) */
        case 5:{let w=lh;for(let j=0;j<3;j++){const e=S.cc[j]-lh;w+=(.5+res*.5)*e*Math.exp(-e*e*kd*.5)*cw[j]}       /* MAGNETIC: harmonics pulled towards the clusters */
          const hw=Math.max(1,Math.min(64,Math.pow(2,w))),i=Math.floor(hw),f=hw-i,ai=A[i]+(A[Math.min(64,i+1)]-A[i])*f;x=(ai*.8+b*.2)*(1+res*1.5*G[h]);break}
        case 8:{const th=2.4*Math.sin(6.283185307*S.cl[0]+h*(.2+wid*.8)+vr(10)*3);x=a*(1+.6*Math.cos(th+6.283185307*S.cl[1]));XP[h]=P[h]+th;break}   /* PHASE */
        case 9:x=(a*.6+b*.4)*(.3+(1+res*3)*G[h]);break;                                                            /* ADAPTIVE */
        case 10:x=a*Math.exp(-(.3+mot*5)*S.nt*Math.pow(h,.75)/6)*(1-.4*S.dust[h]);break;                        /* DECAYING: the top dies away first, dusty */
        case 11:{const kk=2+Math.floor(Math.min(2.99,d.vpos*3+vr(8)));x=(a+(S.tmp[h]-a)*.9)*(.35+res*2.2*G[h])*(h%kk===0?1.7:.5);break}}   /* + a harmonic grid (every 2nd/3rd/4th): gritty, hollow, still harmonic */
      X[h]=x}
    /* DAMPING, per-harmonic limits, blend by the mask, phases, smoothing in time */
    const kt=1-.85*smo,TP=2*Math.PI;
    for(let h=1;h<=64;h++){let x=X[h]*Math.exp(-damp*2.6*Math.max(0,LH[h]-2.3)/3.7);const L=3*A[h]+.35*Amax/Math.pow(h,1+damp);   /* at most 3x what the host has, plus a gentle roll-off allowance for harmonics it lacks */if(x>L)x=L;if(!(x>=0))x=0;
      const m=Math.min(1,M[h]),o=A[h]+(x-A[h])*m;let dp=XP[h]-P[h];dp-=TP*Math.round(dp/TP);
      S.cur[h]+=(o-S.cur[h])*kt;S.cph[h]=P[h]+dp*m*(1-coh*.95)}
    /* BAND-LIMIT for the pitch (gentle taper below Nyquist) and level-match to the host */
    let Eh=0,Eo=0;for(let h=1;h<=64;h++){const xn=h*ft*top/(.5*sr),bl=xn<.55?1:xn>.92?0:.5+.5*Math.cos(3.141592654*(xn-.55)/.37);S.bl[h]=bl;Eh+=A[h]*A[h]*bl*bl;Eo+=S.cur[h]*S.cur[h]*bl*bl}
    const sa=S.sa;sa.fill(0);
    if(mode===4){/* SUBHARMONIC: half-harmonics from a two-cycle table (a true octave-down architecture, not a fake in one cycle) */const am=Math.min(1,vI*1.5);
      sa[1]=am*.75*A[1];for(let k=3;k<=15;k+=2){const j=(k-1)>>1;sa[k]=am*.55*Math.sqrt(A[j]*A[j+1])/(1+(k-1)*.15)}for(let k=1;k<=15;k+=2)Eo+=sa[k]*sa[k]}
    let gt=Eo>1e-12?Math.sqrt(Eh/Eo):1;if(mode===10)gt=Math.pow(gt,.25);gt=Math.max(.35,Math.min(2.5,gt));S.g+=(gt-S.g)*.3;
    /* BUILD the new table (and the sub table) */
    const ti=S.ti^1,Tn=S.T[ti],Un=S.U[ti],st=S.st,gn=S.g;Tn.fill(0);Un.fill(0);
    for(let h=1;h<=64;h++){const a=S.cur[h]*S.bl[h]*gn;if(!(a>1e-5))continue;let j=Math.round(S.cph[h]*325.9493234)%2048;if(j<0)j+=2048;for(let i=0;i<2048;i++){Tn[i]+=a*st[j];j=(j+h)&2047}}
    for(let k=1;k<=15;k+=2){const a=sa[k]*gn;if(!(a>1e-5))continue;let j=0;for(let i=0;i<2048;i++){Un[i]+=a*st[j];j=(j+k)&2047}}
    let pk=0;for(let i=0;i<2048;i++){const v=Math.abs(Tn[i]+Un[i]);if(v>pk)pk=v}if(pk>2.2){const k=2.2/pk;for(let i=0;i<2048;i++){Tn[i]*=k;Un[i]*=k}}   /* peak guard */
    Tn[2048]=Tn[0];Un[2048]=Un[0];S.ti=ti;S.xf=0;
    for(let h=1;h<=64;h++)S.prev[h]=S.cur[h]}
  /* ===== SPORES: granular cloud from the target (mutator 5) =====
     A 131072-sample buffer (2.7 s) of the target; up to 24 grains with a raised-cosine window (1024-point table), linear
     interpolated reads, equal-power pan. Grain start points are always behind the write head (a pitched-up grain starts far
     enough back never to overtake it), so there are no clicks from reading across the newest sample. */
  spInit(){const S={B:new Float32Array(131072),w:0,ns:0,long:false,n:32,on:new Uint8Array(32),pos:new Float64Array(32),inc:new Float32Array(32),len:new Float32Array(32),age:new Float32Array(32),
      gl:new Float32Array(32),gr:new Float32Array(32),gw:new Uint8Array(32),wins:[],cnt:0,rs:9973,gt:new Float32Array(10),g:new Float32Array(10),gen:-1,aset:true,anc:0,ol:0,or:0,fl:0,fr:0,per:0,
      tg:1,tf:false,gp:0,scp:0,fbm:0,tl:0,tr:0,hl:0,hr:0,lc:0,dk:1};
    /* grain WINDOWS: 0 Soft (Hann), 1 Pluck (fast attack, decay), 2 Swell (rise, quick release), 3 Flat (square-ish, soft edges) */
    for(let w=0;w<4;w++){const W=new Float32Array(1025);for(let i=0;i<=1024;i++){const t=i/1024;
      W[i]=w===0?Math.pow(Math.sin(3.141592654*t),2):w===1?Math.min(1,t/.04)*Math.exp(-4.5*Math.max(0,t-.04))*(1-Math.pow(t,8)):w===2?Math.pow(t,1.6)*Math.min(1,(1-t)/.08):Math.min(1,t/.12,(1-t)/.12)}
      S.wins.push(W)}S.g[0]=S.gt[0]=.08;S.g[1]=S.gt[1]=15;this.SO=S}
  /* ===== SWARM: a cross-modulating cluster of 2-8 oscillators from the target (mutator 6) =====
     After the cluster ideas of the Forge TME Vhikk X, written from scratch. Each voice = sine blended with the target's own
     wave (a band-limited table rebuilt from the target every 2048 samples, crossfaded), at its own ratio, level and pan, modulated
     by its SOURCE voice (last sample's output): WARP < 0 = phase modulation, WARP > 0 = exponential FM (up to 2.5 octaves).
     CHAOS = self phase-feedback + slow per-voice drift. RING = ring mod by the source. Voices glide to each generation's places;
     phases restart at every key press (so a held snapshot replays the same). Cost: 8 voices x (1 sin + 1 table read). */
  /* ===== ORGANIC WAVE DNA: band-limited, conditioned oscillator tables (Osc 1 = 0, Osc 2 = 1) =====
     Every 256 samples (if anything changed) the oscillator's whole cycle (warp, wave, mutate, fold, wavetable frame) is rendered
     at 1024 points, FFT'd, band-limited for its pitch with a smooth raised-cosine taper below Nyquist (allowing for chord/spread
     ratios, FM and cross-mod), conditioned (Softness: A(n)/n^alpha; Warmth: tilt + low-mid lift; Odd/Even; Fundamental; Top
     limit; Rounding), gain-matched, inverse-FFT'd and played with 4-point cubic Hermite, crossfading from the last table so
     nothing steps. Vintage (asymmetry + soft saturation) is applied to the cycle BEFORE the FFT, so it adds harmonics without
     aliasing. On the Daisy: two 1024-point real FFTs per update per oscillator (~150 ops a sample at a 256-sample hop). */
  otInit(){const N=1024,F=n=>new Float32Array(n);this.OT={N,re:new Float64Array(N),im:new Float64Array(N),cs:new Float64Array(N/2),sn:new Float64Array(N/2),
      T:[[F(N+4),F(N+4)],[F(N+4),F(N+4)],[F(N+4),F(N+4)]],ti:[0,0,0],xf:[1,1,1],cnt:[1e9,1e9,1e9],has:[false,false,false],sig:['','',''],hop:256,o3:{P:1,ka:1,sy:false,r:1},ps3:0,on3:false,tg:[new Float64Array(512).fill(1),new Float64Array(512).fill(1),new Float64Array(512).fill(1)],lm:new Float64Array(512),cl:new Float64Array(512),lin:false,
      dc:new Float64Array(9),dt:new Float64Array(9),dr:new Uint32Array(9),dk:new Float64Array(9),dm:new Float64Array(9).fill(1),wp:new Float64Array(9),wo:new Float64Array(9),dcnt:0};
    for(let i=0;i<N/2;i++){this.OT.cs[i]=Math.cos(2*Math.PI*i/N);this.OT.sn[i]=-Math.sin(2*Math.PI*i/N)}
    for(let k=0;k<9;k++){this.OT.dr[k]=(k+1)*2654435761>>>0;this.OT.wp[k]=k*.173%1}}
  otFFT(re,im){const O=this.OT,n=O.N;for(let i=1,j=0;i<n;i++){let b=n>>1;for(;j&b;b>>=1)j^=b;j^=b;if(i<j){let t=re[i];re[i]=re[j];re[j]=t;t=im[i];im[i]=im[j];im[j]=t}}
    for(let len=2;len<=n;len<<=1){const st=n/len,h=len>>1;for(let i=0;i<n;i+=len)for(let j=0;j<h;j++){const wr=O.cs[j*st],wi=O.sn[j*st],a=i+j,b=a+h,vr=re[b]*wr-im[b]*wi,vi=re[b]*wi+im[b]*wr;re[b]=re[a]-vr;im[b]=im[a]-vi;re[a]+=vr;im[a]+=vi}}}
  /* build oscillator k's table for pitch ft, highest ratio top */
  /* one cycle of oscillator k into x (time domain); wp = a wave position to use instead of the knob (morph frames) */
  otRender(k,x,c,d,T1,T2,T3,T3b,m3,wp){const O=this.OT,N=O.N,o3=O.o3,sw=c.wave,s2=c.o2wave;if(wp!==undefined){if(k===0)c.wave=wp;else c.o2wave=wp}
    for(let i=0;i<N;i++){const ph=i/N;let y;if(k===0)y=MutEngine.voice(ph,c,d,T1);else if(k===1)y=MutEngine.shapeX(ph,c.o2wave,T2);
      else if(o3.sy){const pa=ph*o3.ka/o3.r;y=MutEngine.osc3(pa-Math.floor(pa),ph,c,m3,T3,T3b)}
      else{const pa=ph*o3.P,pb=ph*o3.P*o3.r;y=MutEngine.osc3(pa-Math.floor(pa),pb-Math.floor(pb),c,m3,T3,T3b)}
      x[i]=y===y?y:0}c.wave=sw;c.o2wave=s2}
  /* build oscillator k's table for pitch ft, highest ratio top.
     OSC 3 (k = 2): one full period of the dual-wave oscillator. Sync modes: one modulator cycle (the carrier restarts each time,
     running ka/ratio as fast); other modes: P carrier cycles (P = 2 when the ratio is 0.5 or 1.5, so it repeats) */
  otBuild(k,ft,top,c,d,T1,T2,T3,T3b,m3){const O=this.OT,N=O.N,re=O.re,im=O.im,sr=this.sr;
    /* MORPH MODES (Osc 1/2 between wave frames: the factory bank's 6 shapes or a wavetable's frames).
       1 ALIGNED: the next frame is circularly shifted to its best cross-correlation with this one, then crossfaded (no
       phase cancellation halfway). 2 SPECTRAL: harmonic magnitudes interpolated, phases moved along the shortest way from the
       aligned frames (phase-coherent spectral morph). 0 LINEAR = the classic sample crossfade. */
    const T=k===0?T1:T2,wv=k===0?c.wave:c.o2wave,nf=T?(T.gen?0:T.nf|0):6,mm=d.dmorph|0;let done=false;
    if(k<2&&mm>0&&nf>1){const pos=Math.max(0,Math.min(.9999,wv))*(nf-1),fa=Math.floor(pos),f=pos-fa;
      if(f>.002&&f<.998){const A=O.ra||(O.ra=new Float64Array(N)),B=O.rb||(O.rb=new Float64Array(N)),Ai=O.ia||(O.ia=new Float64Array(N)),Bi=O.ib||(O.ib=new Float64Array(N));
        this.otRender(k,A,c,d,T1,T2,T3,T3b,m3,fa/(nf-1)+1e-6);this.otRender(k,B,c,d,T1,T2,T3,T3b,m3,Math.min(.99999,(fa+1)/(nf-1)));
        /* cross-correlation via FFT: corr = IFFT(A * conj(B)) */
        Ai.fill(0);Bi.fill(0);const a2=Float64Array.from(A),b2=Float64Array.from(B);this.otFFT(a2,Ai);this.otFFT(b2,Bi);
        for(let h=0;h<N;h++){re[h]=a2[h]*b2[h]+Ai[h]*Bi[h];im[h]=-(Ai[h]*b2[h]-a2[h]*Bi[h])}this.otFFT(re,im);
        let L=0,bv=-1e30;for(let i=0;i<N;i++)if(re[i]>bv){bv=re[i];L=i}
        let d1=0,d2=0;for(let i=0;i<N;i++){d1+=A[i]*B[(i+L)%N];d2+=A[i]*B[(i-L+N)%N]}const sh=d1>=d2?L:N-L;
        if(mm===1){for(let i=0;i<N;i++){re[i]=A[i]*(1-f)+B[(i+sh)%N]*f;im[i]=0}}
        else{for(let i=0;i<N;i++){re[i]=B[(i+sh)%N];im[i]=0}this.otFFT(re,im);   /* aligned B spectrum */
          for(let h=1;h<N/2;h++){const ma=Math.hypot(a2[h],Ai[h]),mb=Math.hypot(re[h],im[h]),m=ma*(1-f)+mb*f;let ph;
            if(ma<1e-9)ph=Math.atan2(im[h],re[h]);else if(mb<1e-9)ph=Math.atan2(Ai[h],a2[h]);else{const pa=Math.atan2(Ai[h],a2[h]),pb=Math.atan2(im[h],re[h]);let dp=pb-pa;dp-=6.283185307*Math.round(dp/6.283185307);ph=pa+dp*f}
            re[h]=m*Math.cos(ph);im[h]=m*Math.sin(ph);re[N-h]=re[h];im[N-h]=-im[h]}re[0]=0;im[0]=0;re[N/2]=0;im[N/2]=0;
          for(let i=0;i<N;i++)im[i]=-im[i];this.otFFT(re,im);for(let i=0;i<N;i++){re[i]/=N;im[i]=0}}
        done=true}}
    if(!done){this.otRender(k,re,c,d,T1,T2,T3,T3b,m3);im.fill(0)}
    const v=d.dvint;if(v>.005){/* VINTAGE: asymmetry (even harmonics) + soft saturation, before the FFT = no aliasing */let m2=0;for(let i=0;i<N;i++)m2+=re[i]*re[i];m2/=N;const g=1+v*2.2,tg=Math.tanh(g);
      let m3=0;for(let i=0;i<N;i++){const x=re[i]+v*.35*(re[i]*re[i]-m2);re[i]=Math.tanh(x*g)/tg;m3+=re[i]*re[i]}m3/=N;const kk=m3>1e-12?Math.sqrt(m2/m3):1;for(let i=0;i<N;i++)re[i]*=kk}   /* level kept */
    this.otFFT(re,im);
    const hb=.45*sr/Math.max(1,ft*top),hu=d.dtop>=.999?1e9:4*Math.pow(128,d.dtop),hl=Math.min(hb,hu),a=d.dsoft*.9,w=d.dwarm,oe=d.doe,fu=d.dfund,rc=6+Math.pow(1-d.dround,2)*500,H2=N/2;
    let E0=0,E1=0;re[0]=0;im[0]=0;
    for(let h=1;h<H2;h++){let g=h>hl?0:h<.7*hl?1:.5+.5*Math.cos(Math.PI*(h-.7*hl)/(.3*hl));const p0=(re[h]*re[h]+im[h]*im[h])*g*g;E0+=p0;
      if(g>0&&h>1){if(a>0)g*=Math.pow(h,-a);if(w!==0){const lh=Math.log2(h);g*=Math.pow(h,-w*.35)*(1+w*.7*Math.exp(-((lh-1.6)/.9)*((lh-1.6)/.9)))}
        if(oe>0&&!(h&1))g*=1-oe*.85;else if(oe<0&&(h&1))g*=1+oe*.85;if(d.dround>.005)g/=1+(h/rc)*(h/rc)}
      else if(h===1&&fu>0)g*=1+fu*1.2;
      re[h]*=g;im[h]*=g;E1+=re[h]*re[h]+im[h]*im[h]}
    const gc=E1>1e-12?Math.max(.4,Math.min(2.5,Math.sqrt(E0/E1))):1;
    /* TAME (experimental, after the Adaptive Psychoacoustic Harmonic Conditioning idea): per harmonic, in real Hz, a reduction
       weighted to where the ear finds harshness (a presence bump around Focus, ~2-6 kHz, plus a sharpness slope above 5 kHz) and
       to harmonics that stick out above their neighbours (peaks over a smoothed spectral envelope). The fundamental and harmonics
       1-3 are never touched; gains glide between updates (no pumping); applied after the level match, so it can only make it
       smoother, never louder. Measured, not listening-test validated. */
    const tm=d.dtame;if(tm>.005){const G=O.tg[k],fc=1800*Math.pow(4,d.dfocus??.5),lm=O.lm,cs=O.cl;lm[0]=0;for(let h=1;h<H2;h++)lm[h]=Math.log(Math.hypot(re[h],im[h])+1e-9);
      cs[0]=0;for(let h=1;h<H2;h++)cs[h]=cs[h-1]+lm[h];
      for(let h=4;h<H2;h++){const fh=h*ft;if(fh>sr*.5)break;const lo=Math.max(1,Math.floor(h/1.3)),hi=Math.min(H2-1,Math.ceil(h*1.3)),env=(cs[hi]-cs[lo-1])/(hi-lo+1),ex=Math.max(0,lm[h]-env-.47);
        const z=Math.log2(fh/fc),wP=Math.exp(-z*z/1.2),wS=fh>5000?Math.min(1,Math.log2(fh/5000)/2):0,gt=1/(1+tm*(1.4*wP+.9*wS+.8*ex));G[h]+=(gt-G[h])*.5;re[h]*=G[h];im[h]*=G[h]}}
    for(let h=1;h<H2;h++){re[N-h]=re[h];im[N-h]=-im[h]}
    re[H2]=0;im[H2]=0;
    /* inverse FFT via the forward one (conjugate), scale 1/N */
    for(let i=0;i<N;i++)im[i]=-im[i];this.otFFT(re,im);
    const ti=O.ti[k]^1,Tn=O.T[k][ti],sc=gc/N;for(let i=0;i<N;i++)Tn[i+1]=re[i]*sc;Tn[0]=Tn[N];Tn[N+1]=Tn[1];Tn[N+2]=Tn[2];Tn[N+3]=Tn[3];
    O.ti[k]=ti;O.xf[k]=O.has[k]?0:1;O.has[k]=true}
  /* 4-point cubic Hermite read of oscillator k's table at phase p (crossfading from the previous table) */
  otRead(k,p){const O=this.OT,N=O.N;p-=Math.floor(p);const x=p*N,i=x|0,f=x-i,h=O.lin?(T)=>T[i+1]+(T[i+2]-T[i+1])*f:(T)=>{const y0=T[i],y1=T[i+1],y2=T[i+2],y3=T[i+3],c1=.5*(y2-y0),c2=y0-2.5*y1+2*y2-.5*y3,c3=.5*(y3-y0)+1.5*(y1-y2);return((c3*f+c2)*f+c1)*f+y1};
    const n=h(O.T[k][O.ti[k]]);if(O.xf[k]>=1)return n;const o=h(O.T[k][O.ti[k]^1]);return o+(n-o)*O.xf[k]}
  /* ANALOGUE DRIFT: 9 slow, correlated random walks (Osc 1 voices 0-3, Osc 2 = 4, common = 8), once a block; deterministic seeds */
  otDrift(n){const O=this.OT,d=this.d,dr=d.ddrift,wa=d.dwand,sr=this.sr;if(dr<.001&&wa<.001){O.dm.fill(1);O.wo.fill(0);return}
    const k=1-Math.exp(-n/(.35*sr));for(let v=0;v<9;v++){O.dk[v]-=n;if(O.dk[v]<=0){O.dr[v]=(Math.imul(O.dr[v],1664525)+1013904223)>>>0;O.dt[v]=O.dr[v]/4294967296*2-1;O.dk[v]=(.4+1.6*((O.dr[v]>>>8)&255)/255)*sr}
      O.dc[v]+=(O.dt[v]-O.dc[v])*k;O.wp[v]+=n*(.07+.03*v)/sr;O.wp[v]-=Math.floor(O.wp[v])}
    for(let v=0;v<8;v++){const cents=dr*(9*O.dc[8]+6*O.dc[v]);O.dm[v]=Math.pow(2,cents/1200);O.wo[v]=wa*.012*Math.sin(6.283185307*O.wp[v])}}
  swInit(){const F=n=>new Float32Array(n);this.SW={r:F(8),l:F(8),p:F(8),w:F(8),tr:F(8).fill(1),tl:F(8),tp:F(8),tw:F(8),src:new Int8Array(8),ph:new Float64Array(8),y:F(8),yn:F(8),dp:F(8),
      A:F(66),P:F(66),T:[F(2049),F(2049)],ti:0,xf:1,cnt:1e9,hop:2048,has:false,init:false,ol:0,or:0};for(let k=0;k<8;k++)this.SW.dp[k]=k*.29%1}
  /* the target's cycle as a band-limited table (harmonics up to Nyquist for the highest voice) */
  swTable(k,ft,top,c,d,T1,T2,T3,T3b,m3){const W=this.SW,S=this.SV;this.vsAna(k,W.A,W.P,c,d,T1,T2,T3,T3b,m3);
    const H=Math.max(1,Math.min(64,Math.floor(.45*this.sr/Math.max(20,ft*top)))),ti=W.ti^1,Tn=W.T[ti],st=S.st;Tn.fill(0);
    for(let h=1;h<=H;h++){const a=W.A[h];if(!(a>1e-5))continue;let j=Math.round(W.P[h]*325.9493234)%2048;if(j<0)j+=2048;for(let i=0;i<2048;i++){Tn[i]+=a*st[j];j=(j+h)&2047}}
    Tn[2048]=Tn[0];W.ti=ti;W.xf=W.has?0:1;W.has=true}
  swRead(p){const W=this.SW,x=p*2048,i=x|0,f=x-i,N=W.T[W.ti],n=N[i]+(N[i+1]-N[i])*f;if(W.xf>=1)return n;const O=W.T[W.ti^1],o=O[i]+(O[i+1]-O[i])*f;return o+(n-o)*W.xf}
  /* one sample of the swarm at base frequency bf; leaves stereo in W.ol / W.or */
  swProc(bf,gk){const W=this.SW,d=this.d,sr=this.sr,wp=d.swwarp,pm=wp<0?-wp*.9:0,fm=wp>0?wp*2.5:0,ch=d.swchaos,rg=d.swring,TP=6.283185307;
    if(W.xf<1)W.xf=Math.min(1,W.xf+1/W.hop);let L=0,R=0,n=0;
    for(let k=0;k<8;k++){W.r[k]+=(W.tr[k]-W.r[k])*gk;W.l[k]+=(W.tl[k]-W.l[k])*gk;W.p[k]+=(W.tp[k]-W.p[k])*gk;W.w[k]+=(W.tw[k]-W.w[k])*gk;
      const lv=W.l[k];if(lv<.0005){W.yn[k]=0;continue}
      const ym=W.y[W.src[k]];W.dp[k]+=(.07+.05*k)/sr;if(W.dp[k]>=1)W.dp[k]-=1;
      const dr=ch>.01?Math.pow(2,ch*.012*Math.sin(TP*W.dp[k])):1;   /* DRIFT: up to ~12 cents of slow wander */
      W.ph[k]+=bf*W.r[k]*dr*(fm>0?Math.pow(2,fm*ym):1)/sr;W.ph[k]-=Math.floor(W.ph[k]);
      let q=W.ph[k]+pm*ym+ch*.25*W.y[k];q-=Math.floor(q);
      const sn=Math.sin(TP*q),wv=W.w[k];let y=wv>.001&&W.has?sn+(this.swRead(q)-sn)*wv:sn;
      if(rg>.001)y+=(y*ym*1.5-y)*rg;
      W.yn[k]=y;const a=(W.p[k]+1)*.7853981634;L+=y*lv*Math.cos(a)*1.414;R+=y*lv*Math.sin(a)*1.414;n+=lv*lv}
    for(let k=0;k<8;k++)W.y[k]=W.yn[k];const g=1/Math.sqrt(Math.max(n,.25));W.ol=L*g;W.or=R*g}
  spRnd(){const S=this.SO;S.rs=(Math.imul(S.rs,1664525)+1013904223)>>>0;return S.rs/4294967296}
  /* one sample of SPORES. x = input (the target oscillator, or the whole voice after the VCA in FX place) */
  spProc(x){const S=this.SO,d=this.d,sr=this.sr,B=S.B,g=S.g,gt=S.gt,fx=d.spplace>.5;
    for(let k=0;k<3;k++)g[k]+=(gt[k]-g[k])*.0005;for(let k=3;k<10;k++)g[k]=gt[k];   /* size, density, scatter glide; the rest switch */
    /* TAIL: when the key goes up the buffer freezes (the cloud keeps replaying the last moment) and fades over Tail seconds */
    const gate=this.gate>.5;if(gate){S.tf=false;S.tg+=(1-S.tg)*.01}else if(d.sptail>.01||d.sptenv>.5||fx){if(S.gp){S.tf=true;S.er=Math.max(1e-4,this.env);/* grains still playing would run past the frozen write head into old audio: continue the
      buffer there with a copy of the last cycles (a whole number of periods back), so they carry on smoothly */const span=S.per>8?Math.ceil(9000/S.per)*S.per:9000,o=Math.round(span);for(let j=0;j<9000;j++)B[(S.w+j)&131071]=B[(S.w-o+j)&131071]}/* AMP ENV, or Tail Off in FX place: the cloud ends with the note's release (before, with Feedback it could ring on for ever) */
      if(d.sptenv>.5||!(d.sptail>.01))S.tg=(d.vca|0)===1?1:Math.min(1,this.env/S.er);   /* AMP ENV: the cloud follows the envelope's release, in step with the note */
      else S.tg*=Math.exp(-1/(.1*Math.pow(200,d.sptail)*sr))}else S.tg+=(1-S.tg)*.01;S.gp=gate;
    /* FEEDBACK: the cloud is written back into the buffer: grains of grains, the sound regrows into itself (soft-limited) */
    /* (frozen = Dormant or a Tail: the write head stops too, so the grains keep reading the frozen moment, not stale audio) */
    if(!(d.spdorm>.5)&&!S.tf){let v=x+d.spfb*.92*S.fbm;if(v>1.5||v<-1.5)v=Math.tanh(v/1.5)*1.5;B[S.w]=v;S.w=(S.w+1)&131071;if(S.w===S.ns)S.long=true}
    S.scp+=d.spscan*d.spscan*(d.spscan>0?1:0)/sr;if(S.scp>2.2)S.scp-=2.2;   /* SCAN: the play position travels back through the buffer (0..1x speed) */
    if(--S.cnt<=0){/* a new spore */
      const sy=d.spsync|0,div=[0,1,2,3,4,6,8][sy]||0,iv=div?60/Math.max(40,d.bpm||120)/div*sr:sr/Math.max(1,g[1]);S.cnt=Math.max(16,iv*(1+(div?.08:1)*g[7]*(this.spRnd()-.5)));
      let k=-1;for(let j=0;j<S.n;j++)if(!S.on[j]){k=j;break}
      if(k>=0){const len=Math.max(96,Math.min(43000,g[0]*sr));let semi=0;const ps=g[3]|0,ch=d.spchord|0;
        /* CHORD: grains land on chord notes (Major, Minor, Sus, Penta, 7th) instead of the style's intervals */
        const CH=[null,[0,4,7,12,16,19],[0,3,7,12,15,19],[0,5,7,12,17,19],[0,2,4,7,9,12],[0,4,7,10,12,16]][ch];
        if((ps||CH)&&this.spRnd()<(CH?Math.max(g[4],.5):g[4])){const r=this.spRnd(),P=CH||(ps===1?[12,-12]:ps===2?[12,19,7,24]:ps===3?[7,-5,5,-7,12]:ps===4?[-12,-24,-12,-5]:null);semi=P?P[Math.floor(r*P.length)]:Math.round(r*24-12)}
        let ratio=Math.pow(2,semi/12);const rev=this.spRnd()<g[5];
        /* SMOOTH: pure intervals so pitched grains stay on the harmonics */
        if(d.spsm>.25&&semi!==0){const J=[.25,1/3,.5,2/3,.75,1,6/5,5/4,4/3,1.5,8/5,5/3,9/5,2,12/5,5/2,3,4];let b=J[0];for(const j of J)if(Math.abs(Math.log(j/ratio))<Math.abs(Math.log(b/ratio)))b=j;ratio=b}
        if(d.spspray>.005)ratio*=Math.pow(2,(this.spRnd()*2-1)*d.spspray*.75/12);   /* SPRAY: each grain detuned up to +-75 cents */
        if(S.aset||(g[8]>.5&&S.anc===0)){S.anc=S.w;S.aset=false}
        const frz=d.spdorm>.5||S.tf,need=64+(rev||frz?len*ratio:Math.max(0,len*(ratio-1))),   /* frozen: the write head stands still, so a forward grain must end before it too */
          free=fx||d.spdorm>.5||S.tf,age=free?1e9:((S.w-S.ns)&131071)+(S.long?131072:0);
        /* POSITION: where the cloud reads from (0 = now … 2 s back), plus Scan travelling; Scatter spreads grains around it */
        const pos=(d.sppos*2+S.scp)*sr,nage=((S.w-S.ns)&131071)+(S.long?131072:0),avail=Math.max(0,Math.min(126000,S.tf?Math.max(nage,4800):age)-need),back=need+Math.min(avail,pos%Math.max(1,avail+1)+this.spRnd()*g[2]*sr);
        let st=g[8]>.5?Math.min(S.w-((S.w-S.anc)&131071),S.w-need)-this.spRnd()*g[2]*sr*.05:S.w-back;   /* anchored: from the anchor moment forwards (never ahead of the write head) */
        if(d.spsm>.05&&S.per>8&&this.spRnd()<Math.min(1,d.spsm*2)){const P=S.per,D=S.w-st;st=S.w-Math.ceil(D/P)*P}   /* SMOOTH: pitch-synchronous grains */
        if(g[8]>.5&&((S.w-S.anc)&131071)>110000)S.anc=S.w;
        if(rev)st+=len*ratio;
        const p=(this.spRnd()*2-1)*g[6],a=(p+1)*.7853981634,ov=Math.max(1,g[1]*g[0]),amp=2.2/Math.pow(ov,.5+.35*Math.min(1,d.spsm*2));
        S.on[k]=1;S.pos[k]=((st%131072)+131072)%131072;S.inc[k]=rev?-ratio:ratio;S.len[k]=len;S.age[k]=0;S.gl[k]=Math.cos(a)*amp;S.gr[k]=Math.sin(a)*amp;S.gw[k]=d.spwin|0}}
    let L=0,R=0;
    for(let k=0;k<S.n;k++){if(!S.on[k])continue;const ph=S.age[k]/S.len[k];if(ph>=1){S.on[k]=0;continue}
      const W=S.wins[S.gw[k]],wi=ph*1024,wj=wi|0,w=W[wj]+(W[wj+1]-W[wj])*(wi-wj),p=S.pos[k],i0=Math.floor(p),f=p-i0,v=B[i0&131071]+(B[(i0+1)&131071]-B[i0&131071])*f,y=v*w;
      L+=y*S.gl[k];R+=y*S.gr[k];S.pos[k]=p+S.inc[k];if(S.pos[k]<0)S.pos[k]+=131072;else if(S.pos[k]>=131072)S.pos[k]-=131072;S.age[k]++}
    S.fbm=(L+R)*.5;
    if(d.spsm>.01){/* Smooth: a gentle low-pass on the cloud */const k=1-Math.exp(-6.283185307*18000*Math.pow(.2,d.spsm)/sr);S.fl+=(L-S.fl)*k;S.fr+=(R-S.fr)*k;L=S.fl;R=S.fr}
    /* TONE: 50 % = flat; down = darker (low-pass to ~550 Hz), up = thinner (high-pass to ~4 kHz) */
    const tn=d.sptone;if(tn<.48){const k=1-Math.exp(-6.283185307*18000*Math.pow(.03,(.5-tn)*2)/sr);S.tl+=(L-S.tl)*k;S.tr+=(R-S.tr)*k;L=S.tl;R=S.tr}
    else if(tn>.52){const k=1-Math.exp(-6.283185307*20*Math.pow(200,(tn-.5)*2)/sr);S.tl+=(L-S.tl)*k;S.tr+=(R-S.tr)*k;L-=S.tl;R-=S.tr}
    /* LOFI: fewer bits and a lower sample rate on the cloud only */
    if(d.splofi>.01){if(++S.lc>=1+d.splofi*20){S.lc=0;const q=Math.pow(2,15-d.splofi*10);S.hl=Math.round(L*8*q)/q/8;S.hr=Math.round(R*8*q)/q/8}L=S.hl;R=S.hr}   /* (x8 first so quiet clouds still crunch instead of vanishing) */
    /* DUCK: the cloud dips while a key is held and swells up in the gaps */
    S.dk+=((gate?1-d.spduck:1)-S.dk)*.0008;
    const gn=S.tg*S.dk;S.ol=L*gn;S.or=R*gn}
  /* SPACE (after Vhikk X's diffuse delay structure, written from scratch): 4 allpass diffusers per side smear the sound, then two
     cross-fed, slowly drifting feedback delays with damping make a dense stereo cloud. Size scales every length, Feed = feedback,
     Drift = how much the delay times wander (a chorus-like shimmer in the tail) */
  vSpace(xl,xr,sr){const V=this.VI,d=this.d,sz=.5+d.vssize*1.6,AP=V.ap,LN=[142,107,379,277,151,113,397,289],g=.62;
    let a=xl,b=xr;for(let k=0;k<4;k++){const B=AP[k],n=Math.min(1023,Math.floor(LN[k]*sz)),i=(V.api-n)&1023,z=B[i],v=a-g*z;B[V.api]=v;a=z+g*v}
    for(let k=4;k<8;k++){const B=AP[k],n=Math.min(1023,Math.floor(LN[k]*sz)),i=(V.api-n)&1023,z=B[i],v=b-g*z;B[V.api]=v;b=z+g*v}
    V.api=(V.api+1)&1023;V.sph+=.13/sr;if(V.sph>=1)V.sph-=1;
    const base=(900+d.vssize*6500),mo=d.vsdrift*60,D0=base+mo*Math.sin(6.283185307*V.sph),D1=base*1.137+mo*Math.cos(6.283185307*V.sph*1.3),F=V.fd,fb=Math.min(.93,.3+.62*d.vsfb);
    const rd=(B,D)=>{const i0=Math.floor(D),f=D-i0,p=B[(V.fdi-i0)&16383];return p+(B[(V.fdi-i0-1)&16383]-p)*f};
    const yl=rd(F[0],D0),yr=rd(F[1],D1);V.fdl[0]+=(yl-V.fdl[0])*.35;V.fdl[1]+=(yr-V.fdl[1])*.35;   /* damping */
    F[0][V.fdi]=a+V.fdl[1]*fb;F[1][V.fdi]=b+V.fdl[0]*fb;V.fdi=(V.fdi+1)&16383;V.sxl=(yl*.8+a*.25);V.sxr=(yr*.8+b*.25)}
  /* for Capture: the last note's snapshot, or (while a key is held) this note's so far: 8 floats = strain (7) + infection */
  /* the virus's own random numbers (spores, tremor): repeatable, so a held note can replay exactly */
  vRnd(){const V=this.VI;V.rs=(Math.imul(V.rs,1664525)+1013904223)>>>0;return V.rs/4294967296}
  /* every running phase that shapes the sound (oscillators, sub, FM, mitosis cells, the virus's own LFOs and random state):
     saved at a note's key press, put back at the key press of a held note, so it starts exactly like the captured one */
  vPh(a,load,n){if(n===undefined)n=184;const V=this.VI,M=this.MC,L=[this.ph,null,null,null,null,null,M.p1,M.p2,M.pa,M.pb];let i=0;
    const f=(o,k)=>{if(load)o[k]=a[i];else a[i]=o[k];i++};
    for(let k=0;k<4;k++)f(this.ph,k);f(this,'pm');f(this,'p2');f(this,'p3a');f(this,'p3b');f(this,'ps');
    for(const k of['ph','fp','wp2','tp','td','pp','sc','sj','syc','rs','tk','pp2'])f(V,k);for(const P of [M.p1,M.p2,M.pa,M.pb])for(let k=0;k<8;k++)f(P,k);
    if(this.SV)for(const k of['sf','lp','cnt','xf','g'])f(this.SV,k);   /* v2: sub-table half-cycle, update timing, level (slots 53-57) */
    i=58;f(this.c,'freq');if(this.SO){f(this.SO,'rs');f(this.SO,'cnt')}   /* the gliding pitch too (slot 58): a held note starts from the same pitch as the captured one */
    i=64;for(const F of [this.F1.s,this.F2.s])for(let k=0;k<48;k++)f(F,k);
    /* slots 160-183: the Mitosis colony as it is gliding (detune, pan, level), so a held note glides in the same way (older 160-slot snapshots skip it) */
    if(n>160){i=160;for(const P of [M.det,M.pan,M.lvl])for(let k=0;k<8;k++)f(P,k)}
    /* (resonators and filters are NOT cleared here: clearing them while the last note still rang made a click on every key press) */}
  vState(){const V=this.VI,on=this.gate>.5&&V.bI>.01,R=on?V.rA:V.rB,n=on?V.rn:V.ln;/* 24 floats + the note's frames */
    return{gate:on,best:Array.from(V.best),last:Array.from(V.last),frames:Array.from(R.subarray(0,n*24),x=>Math.round(x*1e4)/1e4),n,phase:Array.from(on?V.qA:V.qB)}}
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
      G.lvl=Math.max(0,Math.min(7,genLevelE(c.freq,rm,sr)|0))}const gxs=1/(Math.max(.04,d.gxt||.04)*sr);{const V=this.VI;V.kin=d.vsin>.01?1-Math.exp(-6.283185307*20000*Math.pow(.025,d.vsin)/sr):1;V.kout=d.vsout>.01?1-Math.exp(-6.283185307*18000*Math.pow(.02,d.vsout)/sr):1}
    const von=d.von>.5,vt=d.vtgt|0,vsI=((d.vsrc|0)===vt?(vt+1)%3:d.vsrc|0),vchr=(d.vrec||1.5)>=30,vka=1-Math.exp(-1/(Math.max(.005,d.vinc||.3)*sr*.3)),vkr=1-Math.exp(-1/(Math.max(.02,d.vrec||1.5)*sr*.3)),vgk=1-Math.exp(-1/(Math.max(.01,(d.vinc||.3)*.5)*sr)),
      vrt=vt===0?1:vt===1?t2:t3,vrs=vsI===0?1:vsI===1?t2:t3;let vSemi=12*Math.log2(vrs/vrt);while(vSemi>12)vSemi-=12;while(vSemi<-12)vSemi+=12;this.vsI=vsI;this.vtI=vt;
      const vsp=von&&(d.vmode|0)<12;this.vsw=vsp?Math.max(0,Math.min(1,d.vmix)):0;   /* v2 spectral mode: the target plays the infected table */
      const vtop=vt===0?(cn?Math.max(...cr.slice(0,cn)):Math.max(1,chord?r3:r2))*(1+c.fm*2):vt===1?(xm===4?1+c.xamt*6:1)*(1+c.xamt*1.2):(sync3?1+c.o3amt*7:1+c.o3amt);
      const swon=d.swon>.5,swt=d.swtgt|0,swgk=1-Math.exp(-1/(Math.max(.005,d.swgl||.08)*sr*.33)),spon=d.spon>.5,mon=d.mon>.5,mtg=d.mtgt|0,mgk=1-Math.exp(-1/(Math.max(.005,d.mgl||.15)*sr*.33));
      const dq=d.dna>.5?(d.dq===undefined?2:d.dq|0):0,dna=dq>0;if(dna){this.otDrift(n);this.OT.hop=[0,512,256,128,64][dq];this.OT.lin=dq===1;this.osM=[1,1,2,4,8][dq]}const o3dna=dna&&!(mon&&mtg===2)&&!(d.son>.5&&(d.stgt|0)===2)&&!(von&&vt===2&&!vsp);const OT=this.OT,dm=OT.dm,wo=OT.wo;
      const o1top=(cn?Math.max(...cr.slice(0,cn)):Math.max(1,chord?r3:r2))*(1+c.fm*2)*(mon&&mtg===0?2:1)*(1+(xm===1||xm===2?c.xamt*1.2:0)),o2top=(xm===4?1+c.xamt*6:1)*(1+(xm===0||xm===2?c.xamt*1.2:0))*(mon&&mtg===1?2:1);
    for(let i=0;i<n;i++){
      if(dna){/* ORGANIC WAVE DNA: rebuild a table when its inputs moved (checked every 256 samples), crossfade old -> new */
        for(let k=0;k<3;k++){if(OT.xf[k]<1)OT.xf[k]=Math.min(1,OT.xf[k]+1/OT.hop);if(++OT.cnt[k]>=OT.hop){OT.cnt[k]=0;
          if(k===1&&!(c.o2lvl>.001||xm===1||xm===2))continue;if(k===2&&!(o3dna&&c.o3lvl>.001))continue;
          if(k===2){const o3=OT.o3,ka=sync3?(m3===7?1+c.o3amt*6:1+c.o3amt*7):1;o3.sy=sync3;o3.ka=ka;o3.r=r3b;o3.P=sync3?1:(Math.abs(r3b-Math.round(r3b))<1e-6?1:2)}
          const ft=k===2?(sync3?c.freq*t3*r3b:c.freq*t3/OT.o3.P):k?c.freq*t2:c.freq,tp=k===2?1:k?o2top:o1top,sg=k===2?[c.o3a.toFixed(4),c.o3b.toFixed(4),c.o3amt.toFixed(4),m3,r3b,T3?T3.nf:0,T3b?T3b.nf:0]:k?[c.o2wave.toFixed(4),T2?(T2.gen?T2.xf+'g'+T2.lvl:T2.nf):0]:[c.wave.toFixed(4),c.morph.toFixed(4),c.mutate.toFixed(4),c.fold.toFixed(4),d.warp,T1?(T1.gen?T1.xf+'g'+T1.lvl+(T1.cur&&T1.cur.length):T1.nf):0];
          const key=sg.join()+'|'+Math.round(Math.log2(ft*tp)*48)+'|'+[d.dsoft,d.dwarm,d.doe,d.dfund,d.dtop,d.dround,d.dvint,d.dmorph,d.dtame,d.dfocus].map(x=>(+x||0).toFixed(3)).join();
          if(key!==OT.sig[k]||(T1&&T1.gen&&T1.xf<1&&k===0)||(k===2&&T3&&T3.gen&&T3.xf<1)){OT.sig[k]=key;this.otBuild(k,ft,tp,c,d,T1,T2,T3,T3b,m3)}}}}
      if(G.xf<1)G.xf=Math.min(1,G.xf+gxs);if(mon)this.mcGlide(mgk);if(this.SP.xf<1)this.SP.xf=Math.min(1,this.SP.xf+gxs);
      for(let j=0;j<ks.length;j++){const k=ks[j];c[k]+=(t[k]-c[k])*.0015}
      /* ADSR */
      const gt=this.gate>.5?1:0;if(gt&&!this.g){this.stage=1;this.fstage=1;
        /* every key press: remember the running phases (Genetic Capture), or put a held Genetic snapshot's back */
        if(d.ghold>.5&&this.gqp)this.vPh(this.gqP,true,this.gqn);else this.vPh(this.gqA,false);
        if(this.SO){this.SO.ns=this.SO.w;this.SO.long=false;this.SO.aset=true}
        if(this.SW){const W=this.SW;for(let k=0;k<8;k++){W.ph[k]=k*.137%1;W.y[k]=0;W.dp[k]=k*.29%1}W.cnt=W.hop}   /* swarm: every note starts the same (repeatable snapshots) */   /* spores: each note's cloud grows from that note (anchor at the key press) */
        /* STRUM: on each new gate, voices come in one after another (Up = low to high, Down, Random) */
        if(cn&&d.strum>.0005){const stp=d.strum*sr,sd=d.sdir|0;let ord=[0,1,2,3].slice(0,cn);if(sd===1)ord.reverse();else if(sd===2)ord.sort(()=>Math.random()-.5);
          for(let k=0;k<cn;k++)this.sc[ord[k]]=k*stp}}if(!gt&&this.g){this.stage=3;this.fstage=3}this.g=gt;
      if(this.stage===1){this.env+=(1.3-this.env)*this.ka;if(this.env>=1){this.env=1;this.stage=2}}
      else if(this.stage===2)this.env+=(d.sus-this.env)*this.kd;
      else if(this.stage===3)this.env+=(0-this.env)*this.kr;
      /* FILTER ENVELOPE (same shape maths as the amp envelope, its own times) */
      if(this.fstage===1){this.fenv+=(1.3-this.fenv)*this.fka;if(this.fenv>=1){this.fenv=1;this.fstage=2}}
      else if(this.fstage===2)this.fenv+=(d.fsus-this.fenv)*this.fkd;
      else if(this.fstage===3)this.fenv+=(0-this.fenv)*this.fkr;
      /* OSC 1 (+ FM from OSC 2 in modes FM 2->1 and FM both) */
      const f0=c.freq,ph=this.ph;let wrap=false;
      /* VIRUS: the infection runs its course (spreads to the strain's peak, then recovers), the strain's traits glide in,
         and PITCH / FEVER / PHASE become one phase offset for the target */
      let voff=0,vI=0;const VI=this.VI;
      if(von){const S_=VI.s,C_=VI.c;for(let k=0;k<24;k++)if(k!==7)C_[k]+=(S_[k]-C_[k])*vgk;
        const pk=S_[7],crs=d.vcourse|0;
        /* the COURSE of the infection */
        if(d.vhold<=.5&&crs===4){/* STEADY: sits at full infection, no envelope */VI.I+=(pk-VI.I)*vgk}
        else if(d.vhold>.5){if(VI.pf&&VI.pn){/* HOLD with a recorded note: every key press plays the captured note's infection again,
            exactly as it went (strain and infection level, 10 ms frames, interpolated); after its end the last frame holds */
            const g=this.gate>.5;if(g&&!VI.pg){VI.pt=0;if(VI.qp)this.vPh(VI.qP,true,VI.qn)}VI.pg=g;const x=Math.min(VI.pt,1e8)/480,i=Math.min(VI.pn-1,Math.floor(x)),j=Math.min(VI.pn-1,i+1),f=Math.min(1,x-i),P=VI.pf;
            for(let k=0;k<24;k++){const a=P[i*24+k];C_[k]=a+(P[j*24+k]-a)*f}VI.I=C_[7];VI.pt++}
          else VI.I+=(pk-VI.I)*vgk}
        else if(crs===2){/* WAVES: rises and falls at Pace */VI.wp+=d.vpace/sr;if(VI.wp>=1)VI.wp-=1;VI.I+=(pk*(.5-.5*Math.cos(6.283185307*VI.wp))-VI.I)*vgk}
        else if(crs===3){/* SEIZURE: sudden attacks at random moments (about Pace per second) */VI.zc-=d.vpace/sr;
          if(VI.zc<=0){VI.zc=.3+Math.random()*1.7;VI.st=1;VI.zk=pk*(.4+.6*Math.random())}
          if(VI.st===1){VI.I+=(VI.zk-VI.I)*Math.min(1,vka*8);if(VI.I>=VI.zk*.95)VI.st=2}else VI.I+=(0-VI.I)*Math.min(1,vkr*6)}
        else{/* NORMAL / RELAPSE (it comes back, weaker each time) */const tg=pk*VI.rl;
          if(VI.st===1){VI.I+=(tg-VI.I)*vka;if(Math.abs(tg-VI.I)<tg*.03+1e-4)VI.st=2}
          else if(VI.st===2&&!vchr){VI.I+=(0-VI.I)*vkr;if(crs===1&&VI.rl>.15&&VI.I<tg*.2){VI.rl*=.7;VI.st=1}}}
        vI=VI.I;VI.fp+=C_[6]/sr;if(VI.fp>=1)VI.fp-=1;
        /* SNAPSHOT source: while the gate is held, remember the exact strain (as sounding) at the most infected moment;
           when the gate goes off that becomes the LAST NOTE (read by vState for Capture) */
        /* record this note (for Capture): frame 0 at the key press, then every 10 ms while the key is held */
        if(d.vhold<=.5){const g=this.gate>.5;if(g&&!VI.gp){VI.rn=0;VI.rk=480;this.vPh(VI.qA,false)}
          if(g){if(++VI.rk>=480){VI.rk=0;if(VI.rn<400){const o=VI.rn*24;for(let k=0;k<24;k++)VI.rA[o+k]=C_[k];VI.rA[o+7]=vI;VI.rn++}}}
          else if(VI.gp&&VI.rn>0){const t=VI.rB;VI.rB=VI.rA;VI.rA=t;VI.ln=VI.rn;VI.rn=0;const q=VI.qB;VI.qB=VI.qA;VI.qA=q}
          VI.gp=g}
        if(this.gate>.5&&d.vhold<=.5){if(vI>VI.bI){VI.bI=vI;for(let k=0;k<24;k++)VI.best[k]=C_[k];VI.best[7]=vI}VI.gw=1}
        else if(VI.gw){VI.gw=0;if(VI.bI>.01)VI.last.set(VI.best);VI.bI=0}
        vI*=Math.max(0,Math.min(1,d.vinf));   /* INFECT knob */
        if(vsp){const SV=this.SV;VI.amp=1;VI.sub=1;if(SV.xf<1)SV.xf=Math.min(1,SV.xf+1/SV.hop);if(++SV.cnt>=SV.hop){SV.cnt=0;this.vsUpdate(f0*vrt,vtop,vI,c,d,T1,T2,T3,T3b,m3)}}else{
        const semi=vI*C_[3]*(vSemi+C_[4])+vI*C_[5]*1.2*Math.sin(6.283185307*VI.fp);
        if(semi!==0){VI.ph+=f0*vrt*(Math.pow(2,semi/12)-1)/sr;VI.ph-=Math.floor(VI.ph)}
        voff=VI.ph+vI*C_[2]*.35*(VI.rsin||0);   /* PHASE: modulated by a sine at the source's pitch (the source's own saw edges made it crackle) */
        /* SPORES: the target's phase jumps to random places (grains), 2-62 times a second */
        if(C_[11]>.002){VI.sc-=(2+C_[12]*60)/sr;if(VI.sc<=0){VI.sc+=.2+this.vRnd()*1.6;VI.sjt=this.vRnd()}VI.sj+=((VI.sjt||0)-VI.sj)*.007;voff+=vI*C_[11]*VI.sj}
        /* SYNC: a phase ramp restarted by every cycle of the source = hard-sync tearing */
        {const spn=vsI===0?ph[0]:vsI===1?this.p2:this.p3a;if(d.vharm>.5){const tph=vt===0?ph[0]:vt===1?this.p2:this.p3a,R=Math.max(1,Math.round(vrs/vrt));let q=tph*R;q-=Math.floor(q);VI.rsin=Math.sin(6.283185307*q)}else VI.rsin=Math.sin(6.283185307*spn);   /* a smooth sine at the source's pitch (Ring / Tumor) */if(spn<VI.sprev)VI.syc=0;VI.sprev=spn;VI.syc+=f0*vrt*(1+C_[10]*4)/sr;
         if(C_[10]>.002)voff+=vI*C_[10]*(VI.syc-Math.floor(VI.syc))}
        /* once-per-sample state for the output traits (used by vMix on both channels) */
        VI.tp+=(3+C_[15]*40)/sr;if(VI.tp>=1){VI.tp-=1;VI.td=.2+this.vRnd()*.6}{const tg=1-vI*C_[14]*(VI.tp<VI.td?0:.95);VI.amp+=(tg-VI.amp)*.004}   /* ~5 ms slew: smooth chops, no clicks */
        VI.pp+=f0*vrt*.5/sr;if(VI.pp>=1)VI.pp-=1;VI.psg=Math.sin(6.283185307*VI.pp);
        {const dn=1+vI*C_[8]*30;VI.dc+=1;VI.dt=VI.dc>=dn;if(VI.dt)VI.dc-=dn;VI.q=Math.pow(2,9-vI*C_[8]*7)}
        VI.wp2+=.21/sr;if(VI.wp2>=1)VI.wp2-=1;{const wv=d.vwand*.8*Math.sin(6.283185307*VI.wp2);VI.wL=1+wv;VI.wR=1-wv}
        /* METAL: resonator length = the source's pitch times the strain's ratio (1, 1.5, 2, 3...) */
        /* SUB WARP: the sub dives (up to about an octave) as the infection grows, with a wobble */
        VI.sub=Math.pow(2,-vI*C_[20]*(1+.45*Math.sin(6.283185307*VI.fp*.7)));
        VI.mi=(VI.mi+1)&4095;VI.md=Math.max(2,Math.min(4000,sr/Math.max(20,f0*vrt*(.5+C_[17]*3.5))))}}
      this.pm+=f0*fr/sr;if(this.pm>=1)this.pm-=1;
      ph[0]+=f0*(cn?cr[0]:1)*dm[0]/sr;if(ph[0]>=1){ph[0]-=1;wrap=true}if(!cn){ph[1]+=f0*r2*dm[1]/sr;if(ph[1]>=1)ph[1]-=1;ph[2]+=f0*r3*dm[2]/sr;if(ph[2]>=1)ph[2]-=1}
      const fmv=c.fm*.9*Math.sin(6.283185307*this.pm)+((xm===1||xm===2)?c.xamt*1.2*this.y2:0)+(vt===0?voff:0);
      let o1,l,r;
      if(cn){/* chord voices, panned across the stereo field */
        let sl=0,sr2=0;o1=0;const vg=this.vg,sc=this.sc;
        for(let k=0;k<cn;k++){if(k){ph[k]+=f0*cr[k]*dm[k]/sr;if(ph[k]>=1)ph[k]-=1}
          if(sc[k]>0){sc[k]--;vg[k]+=(0-vg[k])*.05}else if(vg[k]<1)vg[k]+=(1-vg[k])*.02;
          let a=ph[k]+fmv;a-=Math.floor(a);const v=this.v1(a,c,d,T1,k);if(!k)o1=v;const vv=v*vg[k];sl+=vv*PL[k];sr2+=vv*PR[k]}
        l=sl*cg*.42*c.o1lvl;r=sr2*cg*.42*c.o1lvl}
      else if(mon&&mtg===0){/* MITOSIS on Osc 1: the cells replace the Spread voices */
        o1=this.mcSum(this.MC.p1,f0/sr,q=>{let a=q+fmv;a-=Math.floor(a);return this.v1(a,c,d,T1)});
        l=this.mL*.42*1.3*c.o1lvl;r=this.mR*.42*1.3*c.o1lvl}
      else{let a0=ph[0]+fmv;a0-=Math.floor(a0);let a1=ph[1]+fmv;a1-=Math.floor(a1);let a2=ph[2]+fmv;a2-=Math.floor(a2);
        o1=this.v1(a0,c,d,T1,0);const o2=this.v1(a1,c,d,T1,1)*w2,o3=this.v1(a2,c,d,T1,2)*w2;
        l=(o1+o2+o3*.35)*.42*c.o1lvl;r=(o1+o3+o2*.35)*.42*c.o1lvl}
      if(von&&!vsp&&vt===0&&vI>.0005&&c.o1lvl>.001){/* VIRUS on Osc 1 (skipped when Osc 1 is silent: dividing by its level 0 gave NaN = silence) */const g1=.42*c.o1lvl*(cn?1:1.6),sv=this.vSrc(vsI,ph[0]+fmv,c,d,T1,T2,T3,T3b,m3);l=this.vMix(l/g1,sv,vI,0)*g1;r=this.vMix(r/g1,sv,vI,1)*g1}
      /* OSC 2: cross-modulated with OSC 1 */
      let y2=0,y2L=0,y2R=0;
      if(c.o2lvl>.001||xm===1||xm===2||(von&&vsI===1)){
        this.p2+=f0*t2*(xm===4?1+c.xamt*6:1)*dm[4]/sr;if(this.p2>=1)this.p2-=1;if(xm===4&&wrap)this.p2=0;
        let q2=this.p2+((xm===0||xm===2)?c.xamt*1.2*o1:0)+(vt===1?voff:0);q2-=Math.floor(q2);
        const am=xm===3?(1-c.xamt)+c.xamt*o1:xm===5?1-c.xamt*.5*(1-o1):1;
        if(mon&&mtg===1){/* MITOSIS on Osc 2: each cell has its own phase (sync resets them all) */
          const P2=this.MC.p2;if(xm===4&&wrap)P2.fill(0);const xo=((xm===0||xm===2)?c.xamt*1.2*o1:0)+(vt===1?voff:0);
          this.mcSum(P2,f0*t2*(xm===4?1+c.xamt*6:1)/sr,q=>{let qq=q+xo;qq-=Math.floor(qq);const y=(d.son>.5&&(d.stgt|0)===1)?this.spl(qq,z=>this.o2r(z,c,T2),1):this.o2r(qq,c,T2);return this.vsw&&vt===1?y+(this.vtab(qq)-y)*this.vsw:y});
          y2L=this.mL*am;y2R=this.mR*am;y2=(y2L+y2R)*.5}
        else{y2=(d.son>.5&&(d.stgt|0)===1)?this.spl(q2,q=>this.o2r(q,c,T2),1):this.o2r(q2+OT.wo[4],c,T2);if(this.vsw&&vt===1)y2+=(this.vtab(q2)-y2)*this.vsw;y2*=am;y2L=y2R=y2}
        this.y2=y2;VI.so[1]=y2;
        if(von&&!vsp&&vt===1&&vI>.0005){/* VIRUS on Osc 2 */const sv=this.vSrc(vsI,q2,c,d,T1,T2,T3,T3b,m3);y2L=this.vMix(y2L,sv,vI,0);y2R=this.vMix(y2R,sv,vI,1)}}
      /* OSC 3: CRAFT-style dual wave */
      let y3=0,y3L=0,y3R=0;
      if(c.o3lvl>.001||(von&&vsI===2)){
        const f3=f0*t3;const vo3=vt===2?voff:0;this.p3b+=f3*r3b/sr;let bw=false;if(this.p3b>=1){this.p3b-=1;bw=true}
        this.p3a+=f3*(sync3?(m3===7?1+c.o3amt*6:1+c.o3amt*7):1)/sr;if(this.p3a>=1)this.p3a-=Math.floor(this.p3a);if(sync3&&bw)this.p3a=0;
        if(mon&&mtg===2){/* MITOSIS on Osc 3: each cell runs its own carrier and modulator phases */
          const M=this.MC,PA=M.pa,PB=M.pb,ka=(sync3?(m3===7?1+c.o3amt*6:1+c.o3amt*7):1);
          this.mcSum(PB,f3*r3b/sr,(qb,k)=>{const sr_=Math.pow(2,M.det[k]/12);const prev=PA[k];PA[k]+=f3*sr_*ka/sr;PA[k]-=Math.floor(PA[k]);
            if(sync3&&qb<f3*sr_*r3b/sr)PA[k]=0;let qa=PA[k]+vo3;qa-=Math.floor(qa);const y=(d.son>.5&&(d.stgt|0)===2)?this.spl(qa,q=>MutEngine.osc3(q,qb,c,m3,T3,T3b),2):MutEngine.osc3(qa,qb,c,m3,T3,T3b);return this.vsw&&vt===2?y+(this.vtab(qa)-y)*this.vsw:y});
          y3L=this.mL;y3R=this.mR}
        else if(o3dna&&OT.has[2]){/* CLEAN: read the band-limited Osc 3 table (its own phase: the modulator's in sync modes) */
          const o3=OT.o3;if(o3.sy)OT.ps3=this.p3b;else{OT.ps3+=f3*dm[5]/(o3.P*sr);OT.ps3-=Math.floor(OT.ps3)}y3=this.otRead(2,OT.ps3+OT.wo[5]);if(this.vsw&&vt===2)y3+=(this.vtab(this.p3a)-y3)*this.vsw;y3L=y3R=y3}
        else{let pa=this.p3a+vo3;pa-=Math.floor(pa);y3=(d.son>.5&&(d.stgt|0)===2)?this.spl(pa,q=>MutEngine.osc3(q,this.p3b,c,m3,T3,T3b),2):MutEngine.osc3(pa,this.p3b,c,m3,T3,T3b);if(this.vsw&&vt===2)y3+=(this.vtab(pa)-y3)*this.vsw;y3L=y3R=y3}
        VI.so[2]=mon&&mtg===2?(y3L+y3R)*.5:y3;
        if(von&&!vsp&&vt===2&&vI>.0005){/* VIRUS on Osc 3 */const sv=this.vSrc(vsI,this.p3a+vo3,c,d,T1,T2,T3,T3b,m3);y3L=this.vMix(y3L,sv,vI,0);y3R=this.vMix(y3R,sv,vI,1)}}
      VI.so[0]=o1;
      let a2L=y2L*c.o2lvl*.42,a2R=y2R*c.o2lvl*.42,a3L=y3L*c.o3lvl*.42,a3R=y3R*c.o3lvl*.42;
      if(swon){/* SWARM: the target oscillator becomes the cross-modulating cluster */const W=this.SW,m=Math.max(0,Math.min(1,d.swmix)),bf=f0*(swt===0?(cn?cr[0]:1):swt===1?t2:t3);
        if(++W.cnt>=W.hop){W.cnt=0;let mx=1;for(let k=0;k<8;k++)if(W.tl[k]>.0005&&W.tr[k]>mx)mx=W.tr[k];let anyw=false;for(let k=0;k<8;k++)if(W.tw[k]>.001&&W.tl[k]>.0005)anyw=true;
          if(anyw)this.swTable(swt,bf,mx*(1+Math.max(0,d.swwarp)*2),c,d,T1,T2,T3,T3b,m3)}
        this.swProc(bf,swgk);
        if(swt===0){const g1=.42*c.o1lvl*1.3;l+=(W.ol*g1-l)*m;r+=(W.or*g1-r)*m}
        else if(swt===1){const g2=.42*c.o2lvl;a2L+=(W.ol*g2-a2L)*m;a2R+=(W.or*g2-a2R)*m}
        else{const g3=.42*c.o3lvl;a3L+=(W.ol*g3-a3L)*m;a3R+=(W.or*g3-a3R)*m}}
      if(spon&&!(d.spplace>.5)){/* SPORES (in the oscillator): the target becomes dry + its grain cloud */const st=d.sptgt|0,m=Math.max(0,Math.min(1,d.spmix)),SO=this.SO;
        SO.per=sr/Math.max(20,f0*(st===0?(cn?cr[0]:1):st===1?t2:t3));
        if(st===0){this.spProc((l+r)*.5);l+=(SO.ol-l)*m;r+=(SO.or-r)*m}
        else if(st===1){this.spProc((a2L+a2R)*.5);a2L+=(SO.ol-a2L)*m;a2R+=(SO.or-a2R)*m}
        else{this.spProc((a3L+a3R)*.5);a3L+=(SO.ol-a3L)*m;a3R+=(SO.or-a3R)*m}}
      l+=a2L+a3L;r+=a2R+a3R;
      if(this.vsw){/* v2 SUBHARMONIC table, at half the target's phase */const SV=this.SV,tph=vt===0?ph[0]:vt===1?this.p2:this.p3a;if(tph<SV.lp)SV.sf^=1;SV.lp=tph;
        if(SV.sa[1]>1e-5||SV.xf<1){const s=this.vsubR((tph+SV.sf)*.5)*.42*this.vsw*(vt===0?c.o1lvl*(cn?1:1.6):vt===1?c.o2lvl:c.o3lvl);l+=s;r+=s}}
      /* SUB */
      /* SUB, or the chord's BASS NOTE (Root/3rd/5th/7th, 1 or 2 octaves down) */
      const sm=d.bon?Math.pow(2,d.bsemi/12-(d.boct||1)):(d.subType|0)===1?.25:.5;this.ps+=f0*sm*(von?VI.sub:1)/sr;if(this.ps>=1)this.ps-=1;
      const st=d.subType|0,sv=(st===2?Math.tanh(5*Math.sin(6.283185307*this.ps)):st===3?(this.ps<.5?4*this.ps-1:3-4*this.ps):Math.sin(6.283185307*this.ps))*c.sub*.6;
      const svv=von&&!vsp&&vI*VI.c[20]>.002?Math.tanh(sv*(1+vI*VI.c[20]*6))*.9:sv;   /* SUB WARP also drives the sub dirty */
      if(route===0){l+=svv;r+=svv}
      /* pre-filter drive (before both filters) */
      if(pdt&&c.pdrive>.001){if(dna){const M=this.osM|0;l=this.pdOS(0,l,pdt,c.pdrive,M);r=this.pdOS(1,r,pdt,c.pdrive,M)}else{l=preDrive(l,pdt,c.pdrive);r=preDrive(r,pdt,c.pdrive)}}
      /* dual filter: coefficients every 8 samples; serial F1->F2 or parallel, MORPH crossfades F1 -> F2 */
      if((this.fcnt++&7)===0){
        const e1=Math.max(0,Math.min(1,c.cutoff+c.envFilt*this.fenv)),e2=Math.max(0,Math.min(1,c.cutoff2+c.env2*this.fenv));
        F1.zdf=F2.zdf=dna;F1.setup(ft1,30*Math.pow(600,e1),c.res,sr);F2.setup(ft2,30*Math.pow(600,e2),c.res2,sr)}
      const m=c.fmorph;
      if(fser){const a1=F1.run(l,0),b1=F1.run(r,1);if(m>.001){l=a1+(F2.run(a1,0)-a1)*m;r=b1+(F2.run(b1,1)-b1)*m}else{l=a1;r=b1}}
      else{const a1=m<.999?F1.run(l,0):0,b1=m<.999?F1.run(r,1):0,a2=m>.001?F2.run(l,0):0,b2=m>.001?F2.run(r,1):0;l=a1*(1-m)+a2*m;r=b1*(1-m)+b2*m}
      if(route===1){l+=svv;r+=svv}
      /* VIRUS on the WHOLE SOUND (after the filters): Hollow, Danger and FX infect everything you hear, whatever the target */
      if(von){const C=VI.c,mx=d.vmix,dl0=l,dr0=r;let vl=l,vr=r;
       if(!vsp&&vI>.0005&&(C[18]>.002||C[19]>.002||C[21]>.002||C[22]>.002||C[23]>.002)){
        if(d.vsin>.01){VI.wi[0]+=(vl-VI.wi[0])*VI.kin;VI.wi[1]+=(vr-VI.wi[1])*VI.kin;vl=VI.wi[0];vr=VI.wi[1]}   /* SOFTEN IN */
        const ho=vI*C[18];if(ho>.002){/* HOLLOW: a comb with negative feedback tuned to the note: hollow, tubey, flanged */
          const Dt=Math.max(2,Math.min(4000,sr/Math.max(30,f0*(1+Math.floor(C[17]*3)))));VI.hD=VI.hD?VI.hD+(Dt-VI.hD)*.002:Dt;const D=VI.hD,fb=-(.55+.33*Math.min(1,ho)),w=Math.min(1,ho*2);
          const B0=VI.hb[0],B1=VI.hb[1],i0=Math.floor(D),fr=D-i0,j0=(VI.hi-i0)&4095,j1=(VI.hi-i0-1)&4095,a=vl+fb*(B0[j0]+(B0[j1]-B0[j0])*fr),b=vr+fb*(B1[j0]+(B1[j1]-B1[j0])*fr);
          B0[VI.hi]=Math.max(-2,Math.min(2,a));B1[VI.hi]=Math.max(-2,Math.min(2,b));vl+=(a*.45-vl)*w;vr+=(b*.45-vr)*w}   /* level-matched to the dry sound */
        VI.hi=(VI.hi+1)&4095;
        const dg=vI*C[19];if(dg>.002){/* DANGER: a screaming resonant band-pass sweeping like a siren (at the Fever rate) */
          const fc=Math.min(sr*.16,f0*Math.pow(2,2.5+2.5*Math.sin(6.283185307*VI.fp*.5))),f=2*Math.sin(3.141592654*fc/sr),q=.06,B=VI.sb;
          for(let k=0;k<2;k++){const x=k?vr:vl;const lo=B[k*2]+f*B[k*2+1],hi=x-lo-q*B[k*2+1],bp=B[k*2+1]+f*hi;B[k*2]=lo;B[k*2+1]=Math.max(-8,Math.min(8,bp));
            const y=x+Math.tanh(bp*.35)*Math.min(1.2,dg*2);if(k)vr=y;else vl=y}}
        const tl=vI*C[22];if(tl>.002){/* TALK: three formant filters gliding between vowels (a-e-i-o-u), a talking / singing sound */
          VI.tk+=(.15+C[12]*2.5)/sr;if(VI.tk>=1)VI.tk-=1;const pos=2+2*Math.sin(6.283185307*VI.tk),v=Math.min(3,Math.floor(pos)),t=pos-v,F=VI.fs;
          for(let ch=0;ch<2;ch++){const x=ch?vr:vl;let y=0;
            for(let k=0;k<3;k++){const fq=MF_VOW[v][k]+(MF_VOW[v+1][k]-MF_VOW[v][k])*t,gn=MF_VA[v][k]+(MF_VA[v+1][k]-MF_VA[v][k])*t,f=2*Math.sin(3.141592654*Math.min(fq,sr*.2)/sr),o=ch*6+k*2;
              const lo=F[o]+f*F[o+1],hi=x-lo-.12*F[o+1],bp=F[o+1]+f*hi;F[o]=lo;F[o+1]=Math.max(-6,Math.min(6,bp));y+=bp*gn}
            y*=.55;y=y/(1+.25*Math.abs(y));const w=Math.min(1,tl*2);if(ch)vr+=(y-vr)*w;else vl+=(y-vl)*w}}
        const sh=vI*C[23];if(sh>.002){/* SHIMMER: an octave-up copy (two-head pitch shifter), sweet and glassy, fed into the echo when FX is on */
          const W=2048,P0=VI.pb[0],P1=VI.pb[1];P0[VI.pi]=vl;P1[VI.pi]=vr;VI.pp2+=1/W;if(VI.pp2>=1)VI.pp2-=1;
          const rd=(B,ph)=>{const dl=W*(1-ph),i0=Math.floor(dl),fr=dl-i0,a=B[(VI.pi-i0)&4095],b=B[(VI.pi-i0-1)&4095];return(a+(b-a)*fr)*Math.sin(3.141592654*ph)};
          const p2=(VI.pp2+.5)%1,ol=rd(P0,VI.pp2)+rd(P0,p2),or=rd(P1,VI.pp2)+rd(P1,p2);vl+=ol*Math.min(1,sh*1.4);vr+=or*Math.min(1,sh*1.4);VI.shl=ol*sh;VI.shr=or*sh}
        else{VI.shl=0;VI.shr=0}
        VI.pi=(VI.pi+1)&4095;
        const ec=vI*C[21];if(ec>.002){/* FX: a warbling ping-pong echo whose time mutates with the strain (crazy at the top) */
          const NV=[.25,.5,.75,1,1.5],tt=NV[Math.min(4,Math.floor(C[15]*5))]*60/Math.max(40,d.bpm||120)*sr;VI.eD=VI.eD?VI.eD+(tt-VI.eD)*.0004:tt;
          const D=Math.max(2,Math.min(65000,VI.eD*(1+.004*Math.sin(6.283185307*VI.fp)))),fb=.35+.5*Math.min(1,ec),E0=VI.eb[0],E1=VI.eb[1];
          const i0=Math.floor(D),fr=D-i0,ra=(VI.ei-i0)&65535,rb=(VI.ei-i0-1)&65535,dl=E1[ra]+(E1[rb]-E1[ra])*fr,dr=E0[ra]+(E0[rb]-E0[ra])*fr;
          E0[VI.ei]=Math.tanh(vl+dl*fb+(VI.shl||0)*.5);E1[VI.ei]=Math.tanh(vr+dr*fb+(VI.shr||0)*.5);vl+=dl*Math.min(1,ec*1.8);vr+=dr*Math.min(1,ec*1.8)}
        VI.ei=(VI.ei+1)&65535;
        if(d.vsout>.01){const k=VI.kout;VI.wa[0]+=(vl-VI.wa[0])*k;VI.wb[0]+=(VI.wa[0]-VI.wb[0])*k;VI.wa[1]+=(vr-VI.wa[1])*k;VI.wb[1]+=(VI.wa[1]-VI.wb[1])*k;vl=VI.wb[0];vr=VI.wb[1]}   /* SOFTEN OUT */
        const w=mx*Math.min(1,vI*4);l=dl0+(vl-dl0)*w;r=dr0+(vr-dr0)*w}
       /* SPACE: the infected sound grows into a diffuse stereo space (more infection = more of it goes in) */
       if(d.vspace>.002){const snd=d.vspace*(.25+.75*Math.min(1,vI*1.5));this.vSpace(l*snd,r*snd,sr);l+=VI.sxl;r+=VI.sxr}}
      /* insert FX: drive */
      const gd=1+c.drive*24,dt=d.dtype|0;
      /* drive 0 = clean: x2 linear gain (level-matches driven sounds), no saturation. A safety knee only above 3.0 (never reached by normal patches).
         Drive 0..0.05 crossfades clean -> drive so the knob has no jump. */
      let cl=0,cR=0;const cw=c.drive<.05?1-c.drive/.05:0;
      if(cw>0){cl=cleanKnee(l*2);cR=cleanKnee(r*2)}
      if(cw>=1){l=cl;r=cR}
      else if(dna){/* ADAA (first-order antiderivative antialiasing): the drive curve's average between this sample and the last,
          from its antiderivative, instead of the curve itself: far less aliasing from the new harmonics, ~2 extra log/exp a sample */
        const b=dt===3?.35*c.drive:0;if((this.osM|0)<=1){l=this.adaa(0,l*gd,dt,b);r=this.adaa(1,r*gd,dt,b)}else{l=this.osN(0,l,gd,dt,b,this.osM);r=this.osN(1,r,gd,dt,b,this.osM)}}
      else if(dt===0){l=Math.tanh(l*gd);r=Math.tanh(r*gd)}
      else if(dt===1){l=Math.max(-1,Math.min(1,l*gd))*.85;r=Math.max(-1,Math.min(1,r*gd))*.85}
      else if(dt===2){l=Math.sin(l*gd*1.2);r=Math.sin(r*gd*1.2)}
      else{const b=.35*c.drive,tb=Math.tanh(b);l=Math.tanh(l*gd+b)-tb;r=Math.tanh(r*gd+b)-tb}
      if(cw>0&&cw<1){l=cl*cw+l*(1-cw);r=cR*cw+r*(1-cw)}
      /* insert FX: crush */
      if(c.crush>.002){const H=1+c.crush*30,q=Math.pow(2,16-c.crush*13);
        this.hc+=1;if(this.hc>=H){this.hc-=H;this.hl=Math.round(l*q)/q;this.hr=Math.round(r*q)/q}l=this.hl;r=this.hr;}
      /* SUB direct: clean, past filter and FX */
      /* INSERT MOD: ring mod, freq shift, comb, phaser, formant, decimate (key-tracked, before the VCA) */
      if(d.instype>.5&&this.ins){this.ins.run(l,r,f0,c,d);l=this.ins.ol;r=this.ins.or}
      if(route===2){l+=svv;r+=svv}
      /* VCA + DC blocker */
      const amp=(d.vca|0)===1?1:this.env,gn=amp*c.level*.32;l*=gn;r*=gn;
      let yl=l-this.dcx[0]+.995*this.dcy[0];this.dcx[0]=l;this.dcy[0]=yl;
      let yr=r-this.dcx[1]+.995*this.dcy[1];this.dcx[1]=r;this.dcy[1]=yr;
      if(spon&&d.spplace>.5){/* SPORES as an FX after the VCA: the whole voice feeds the cloud, the dry voice stays, the cloud is added on top
         and rings on after the note (Tail, Feedback) */const SO=this.SO,m=Math.max(0,Math.min(1,d.spmix));SO.per=sr/Math.max(20,f0);this.spProc((yl+yr)*.5*2.5);
        yl=yl*(1-m*.35)+SO.ol*m*.4;yr=yr*(1-m*.35)+SO.or*m*.4}
      if(yl===yl&&yr===yr){L[i]=yl;R[i]=yr}else{L[i]=R[i]=0;this.reset()}}
    /* send FX chain after the VCA, so tails ring on after the note */
    {const a=Math.min(1,.0015*n),fk=this.fxk;for(let j=0;j<fk.length;j++){const k=fk[j];c[k]+=(t[k]-c[k])*a}} /* FX settings: smoothed once per block */
    if(this.fx3)this.fx3.process(L,R,n,c,d);   /* FX MOD: chorus, ensembles, phasers… before Motion and Space */
    if(this.fx1)this.fx1.process(L,R,n,c,d);if(this.fx2)this.fx2.process(L,R,n,c,d)}
  /* recover from a blown-up filter or any bad state instead of going silent for good */
  reset(){this.F1.reset();this.F2.reset();if(this.fx3)this.fx3.clear();if(this.ins)this.ins.clear();if(this.SW){const W=this.SW;W.y.fill(0);W.yn.fill(0);W.ph.fill(0)}if(this.fx1)this.fx1.clear();if(this.fx2)this.fx2.clear();this.dcx=[0,0];this.dcy=[0,0];this.y2=0;this.hl=this.hr=0;for(const k of this.keys)if(!(this.c[k]===this.c[k]))this.c[k]=this.t[k];
    /* the virus keeps delay lines and filters of its own: clear them too, or one bad value would keep the module silent */
    const V=this.VI;if(V){for(let k=0;k<V.s.length;k++){if(!isFinite(V.s[k]))V.s[k]=0;V.c[k]=V.s[k]}V.c[7]=0;V.I=0;V.ph=0;V.sj=0;V.syc=0;V.sprev=0;V.amp=1;V.sub=1;V.so.fill(0);V.dh.fill(0);V.sb.fill(0);
      V.hb[0].fill(0);V.hb[1].fill(0);if(this.SO){const S=this.SO;S.B.fill(0);S.on.fill(0);S.fbm=0;S.fl=S.fr=S.tl=S.tr=S.hl=S.hr=0;S.tg=1;S.dk=1}if(this.SV){const S=this.SV;S.T[0].fill(0);S.T[1].fill(0);S.U[0].fill(0);S.U[1].fill(0);S.cur.fill(0);S.prev.fill(0);S.g=1;S.cnt=1e9}V.eb[0].fill(0);V.eb[1].fill(0);V.mb[0].fill(0);V.mb[1].fill(0)}
    if(!isFinite(this.ph[0])||!isFinite(this.p2)||!isFinite(this.p3a)||!isFinite(this.p3b)||!isFinite(this.ps)){this.ph=[0,0,0,0];this.p2=this.p3a=this.p3b=this.ps=this.pm=0}}
}
