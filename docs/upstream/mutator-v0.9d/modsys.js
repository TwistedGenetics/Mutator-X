/* MUTATOR modulation system v0.2: runs on the Daisy at control rate in the firmware.
 * DOM-free, fixed-size state, so it ports to C++ next to engine.js.
 *  - Adsr:      control-rate copy of the VCA envelope, used as the ENV mod source
 *  - Performer: 16-step curve sequencer (after HELIX): per-step level + shape, loop modes, swing,
 *               triggered by GATE (retrig), stepped by CLOCK, or free-running
 *  - MotionLane: Genetic Motion Engine playback of a recorded encoder move
 *  - applyMatrix: sources x destinations with bipolar depth
 */
const PERF_SHAPES=['Hold','Ramp up','Ramp down','Smooth','Triangle','Decay','Gate 1/2','Gate 1/4','Roll x2','Roll x4','Off'];
const PERF_SH=['HLD','UP','DN','SMO','TRI','DEC','G½','G¼','R2','R4','OFF'];
const PERF_LOOPS=['Forward','Backward','Ping-pong','Random'];
const PERF_TRIGS=['Gate retrig','Clock step','Free run'];
function perfCurve(c,t){switch(c){
  case 0:return 1;case 1:return t;case 2:return 1-t;case 3:return t*t*(3-2*t);
  case 4:return 1-Math.abs(2*t-1);case 5:return Math.exp(-5*t);case 6:return t<.5?1:0;case 7:return t<.25?1:0;
  case 8:return (t*2)%1<.5?1:0;case 9:return (t*4)%1<.5?1:0;default:return 0}}

class Adsr{
  constructor(){this.v=0;this.stage=0;this.g=0;this.a=.005;this.d=.25;this.s=.7;this.r=.3}
  tick(dt,gate){const g=gate?1:0;if(g&&!this.g)this.stage=1;if(!g&&this.g)this.stage=3;this.g=g;
    if(this.stage===1){this.v+=(1.3-this.v)*(1-Math.exp(-1.47*dt/Math.max(this.a,.001)));if(this.v>=1){this.v=1;this.stage=2}}
    else if(this.stage===2)this.v+=(this.s-this.v)*(1-Math.exp(-4.6*dt/Math.max(this.d,.005)));
    else if(this.stage===3)this.v+=(0-this.v)*(1-Math.exp(-4.6*dt/Math.max(this.r,.005)));
    return this.v}}

class Performer{
  constructor(){this.lv=new Float32Array(16).fill(0);this.sh=new Uint8Array(16);this.len=16;this.loop=0;this.trig=0;this.rate=8;this.swing=0;
    this.n=0;this.t=0;this.run=false;this.stepDur=.125;this.lastClk=-1;this.clock=0;this.val=0;this.k=0}
  stepAt(n){const L=this.len;if(n<0)n=0;switch(this.loop){
    case 1:return L-1-(n%L);
    case 2:{if(L<2)return 0;const P=2*L-2,m=n%P;return m<L?m:P-m}
    case 3:{let x=(n*2654435761)>>>0;x^=x>>>15;x=Math.imul(x,0x2c1b3c6d)>>>0;x^=x>>>12;return x%L}
    default:return n%L}}
  gate(){if(this.trig===0||this.trig===1){this.n=0;this.t=0;this.run=true}}
  clk(now){if(this.trig!==1)return;if(this.lastClk>=0)this.stepDur=Math.max(.01,Math.min(2,now-this.lastClk));this.lastClk=now;
    if(!this.run){this.run=true;this.n=0}else this.n++;this.t=0}
  tick(dt){
    if(this.trig===2)this.run=true;
    if(this.run){
      if(this.trig===1)this.t=Math.min(.999,this.t+dt/this.stepDur);
      else{const sw=(this.n%2===0)?1+this.swing*.5:1-this.swing*.5;this.t+=dt*this.rate/sw;while(this.t>=1){this.t-=1;this.n++}}}
    const k=this.stepAt(this.n),v=this.lv[k],c=this.sh[k];this.k=k;
    this.val=!this.run?0:c===3?v+(this.lv[this.stepAt(this.n+1)]-v)*perfCurve(3,this.t):v*perfCurve(c,this.t);
    if(!(this.val===this.val))this.val=0;
    return this.val}}

class MotionLane{
  /* a recorded knob move played back.
     dir (play mode): 'Forward' = Loop, 'One shot' = once then holds the last value, 'Ping-pong' = forwards then backwards
     (each way one length), 'Reverse' = loop backwards.
     sync: 0 = Free (the recording's own length / Rate), else the length is a musical value at the module tempo
     (MOTION_SYNC: 1/16, 1/8, 1/4, 1/2, 1 bar, 2 bars, 4 bars).  retrig: restart from the beginning on every key press. */
  constructor(){this.data=null;this.mean=.5;this.len=0;this.ph=0;this.rate=1;this.dir='Forward';this.sync=0;this.retrig=0;this.play=false;this.rec=false;this.buf=null;this.val=0}
  dur(bpm){const b=MOTION_SYNC_BEATS[this.sync|0];return b?b*60/Math.max(20,bpm||120):Math.max(.05,this.len||1)/this.rate}
  pos(){const p=this.ph;return this.dir==='Reverse'?1-(p-Math.floor(p)):this.dir==='Ping-pong'?1-Math.abs((p%2)-1):this.dir==='One shot'?Math.min(1,p):p-Math.floor(p)}
  tick(dt,bpm,edge){if(!(this.play&&this.data)){this.val=0;return 0}
    if(edge&&this.retrig)this.ph=0;
    this.ph+=dt/this.dur(bpm);
    if(this.dir==='One shot'){if(this.ph>1)this.ph=1}else if(this.dir==='Ping-pong'){if(this.ph>=2)this.ph-=2*Math.floor(this.ph/2)}else if(this.ph>=1)this.ph-=Math.floor(this.ph);
    const N=this.data.length,x=Math.min(.99999,this.pos())*(N-1),i=Math.floor(x),f=x-i,v=this.data[i]*(1-f)+this.data[Math.min(N-1,i+1)]*f;
    this.val=Math.max(-1,Math.min(1,(v-this.mean)*2));return this.val}}
const MOTION_MODES=['Forward','One shot','Ping-pong','Reverse'],MOTION_MODE_NAMES=['Loop','One shot','Ping-pong','Reverse'];
const MOTION_SYNC=['Free','1/16','1/8','1/4','1/2','1 bar','2 bars','4 bars'],MOTION_SYNC_BEATS=[0,.25,.5,1,2,4,8,16];

/* sources: CV1 CV2 CV3 M1 M2 M3 M4 LFO ENV PERF
   dests: WAVE MORPH MUTATE FM FOLD CUTOFF SPREAD DRIVE CRUSH PITCH X-MOD(osc 2) O3 WAVE O3 MOD CUTOFF 2 FILTER MORPH PRE DRIVE MOTION MIX SPACE MIX
          INVERSION CHORD TYPE CHORD DEGREE (0.5 = no change; PERF -> DEGREE = chord progression) */
const MOD_SRC=['CV 1','CV 2','CV 3','M1','M2','M3','M4','LFO','ENV','PERF','MUT','GEN'];
const MOD_DEST=['wave','morph','mutate','fm','fold','cutoff','spread','drive','crush','pitch','xamt','o3a','o3amt','cutoff2','fmorph','pdrive','fx1mix','fx2mix','inv','ctype','cdeg','vscan','vmix','vinf','vpos','vres','spmix','spscat','emac','escan','sppos','spfb','swspan','swwarp','swmix','fx3mix','insfreq','insamt','dsoft','dwarm'];
function applyMatrix(base,M,src,out,quantPitch){
  for(let di=0;di<MOD_DEST.length;di++){
    let acc=0;for(let s=0;s<MOD_SRC.length;s++){const m=M[s][di],v=src[s];if(m&&v===v)acc+=m*v}
    const d=MOD_DEST[di];
    if(d==='pitch'){const st=acc*12;out.pitch=quantPitch?Math.round(st):st}
    else{const b=base[d]===base[d]?base[d]:0;out[d]=Math.max(0,Math.min(1,b+acc*.5))}}
  return out}
