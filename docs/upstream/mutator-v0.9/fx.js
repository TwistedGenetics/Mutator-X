/* MUTATOR send FX v0.7 (browser proof of concept): plain-maths, fixed-size state, ports to C++ next to engine.js.
 *   Chain after the VCA:  MOTION (FX 1)  ->  SPACE (FX 2)  ->  out
 *   MOTION: 0 Off 1 Tape Echo 2 Reverse Echo 3 Pitch Spiral 4 Stutter 5 Ensemble 6 Jet Flanger 7 Barberpole 8 Grain Cloud
 *   SPACE : Horizon (from TwistedGenetics/Super-Massive, BSD-3): one 8-line feedback delay network with
 *           mode recipes, + Shimmer Up / Shimmer Down (pitch shifter in the loop) and Black Hole. Freeze holds the tail.
 * Firmware notes: delay memory lives in SDRAM (Motion 2 x 2.7 s, Space 8 x 1.4 s, float or int16), the LFOs are
 * magic-circle oscillators, Hilbert/allpass coefficients are constants. No allocation in process().
 */
class MutPShift{ /* two-tap rotating-delay pitch shifter, ~43 ms window */
  constructor(){this.b=new Float32Array(4096);this.w=0;this.p=0}
  run(x,ratio){const b=this.b,W=2000;b[this.w]=x;this.p+=(1-ratio)/W;this.p-=Math.floor(this.p);let y=0;
    for(let k=0;k<2;k++){const ph=(this.p+k*.5)%1,d=1+ph*W,r=this.w-d+4096,i=Math.floor(r),f=r-i,a=b[i&4095],c=b[(i+1)&4095];y+=(a+(c-a)*f)*Math.sin(3.14159265*ph)}
    this.w=(this.w+1)&4095;return y*.7071}
  clear(){this.b.fill(0)}
}
class MutMotion{
  static DIV=[.125,1/6,.25,1/3,.375,.5,2/3,.75,1,4/3,1.5,2,3];
  constructor(sr){this.sr=sr;this.N=131072;this.bl=new Float32Array(this.N);this.br=new Float32Array(this.N);this.w=0;
    this.lp=[0,0];this.hp=[0,0];this.ph=[0,0,0,0];this.t=0;this.seg=0;this.rep=false;this.rs=0;this.rr=1;this.rpos=0;
    this.psL=new MutPShift();this.psR=new MutPShift();this.hz=new Float32Array(32);this.fsp=0;this.dly=0;this.g=[];for(let i=0;i<6;i++)this.g.push({p:0,len:1,pos:0,rate:1,amp:0});this.rnd=12345;this.type=-1}
  clear(){this.bl.fill(0);this.br.fill(0);this.lp=[0,0];this.hp=[0,0];this.psL.clear();this.psR.clear();this.hz.fill(0);this.rep=false}
  rand(){this.rnd=(Math.imul(this.rnd,1103515245)+12345)>>>0;return this.rnd/4294967296}
  rd(buf,d){const N=this.N,r=this.w-d+N*2,i=Math.floor(r),f=r-i,a=buf[i%N],b=buf[(i+1)%N];return a+(b-a)*f}
  time(c,d){/* ms, or tempo-synced division */return d.fx1sync?60000/Math.max(40,d.bpm||170)*MutMotion.DIV[Math.min(12,Math.floor(c.fx1time*12.999))]:10+Math.pow(c.fx1time,2)*2690}
  /* Hilbert pair (Niemitalo coefficients): two allpass chains 90 degrees apart */
  hil(x,o){const A=[.6923878,.9360654322959,.9882295226860,.9987488452737],B=[.4021921162426,.8561710882420,.9722909545651,.9952884791278],z=this.hz;
    let a=x,b=x;for(let k=0;k<4;k++){const q=A[k]*A[k];const ya=q*(a+z[o+k*2+1])-z[o+k*2];z[o+k*2]=a;z[o+k*2+1]=ya;a=ya;
      const r=B[k]*B[k];const yb=r*(b+z[o+8+k*2+1])-z[o+8+k*2];z[o+8+k*2]=b;z[o+8+k*2+1]=yb;b=yb}
    const prev=z[o+16];z[o+16]=b;return [a,prev]}
  process(L,R,n,c,d){const ty=d.fx1type|0,mix=c.fx1mix;if(ty!==this.type){this.clear();this.type=ty}if(!ty||mix<.001)return;
    const sr=this.sr,N=this.N,fb=c.fx1fb,tone=c.fx1tone,mod=c.fx1mod,width=c.fx1width,tms=this.time(c,d),D=Math.max(8,Math.min(N-4,tms*.001*sr));
    const lpA=Math.min(1,Math.exp(-6.2832*(800+Math.pow(Math.max(0,1-tone),.5)*14000)/sr)),bl=this.bl,br=this.br;
    for(let i=0;i<n;i++){const xl=L[i],xr=R[i];let yl=0,yr=0;this.t++;
      switch(ty){
        case 1:{/* TAPE ECHO: wow + flutter, saturating darkening loop, ping-pong by Width */
          this.ph[0]+=.5/sr;this.ph[1]+=6.8/sr;const wob=(Math.sin(6.2832*this.ph[0])*.006+Math.sin(6.2832*this.ph[1])*.0012)*mod*D;
          yl=this.rd(bl,D+wob);yr=this.rd(br,D*1.0+wob*1.1);
          this.lp[0]=yl+(this.lp[0]-yl)*lpA;this.lp[1]=yr+(this.lp[1]-yr)*lpA;yl=this.lp[0];yr=this.lp[1];
          const g=fb*1.05,cl=yr*width+yl*(1-width),cr=yl*width+yr*(1-width);
          bl[this.w]=Math.tanh(xl+cl*g);br[this.w]=Math.tanh(xr*(1-width)+cr*g);break}
        case 2:{/* REVERSE ECHO: two crossfaded readers sweep backwards through a Time-long window */
          for(let k=0;k<2;k++){const ph=((this.t/D)+k*.5)%1,dd=2*ph*D+1,wv=Math.sin(3.14159265*ph);yl+=this.rd(bl,dd)*wv;yr+=this.rd(br,dd*1.003)*wv}
          yl*=.75;yr*=.75;this.lp[0]=yl+(this.lp[0]-yl)*lpA;this.lp[1]=yr+(this.lp[1]-yr)*lpA;
          bl[this.w]=xl+this.lp[0]*fb*.85;br[this.w]=xr+this.lp[1]*fb*.85;yl=this.lp[0];yr=this.lp[1];break}
        case 3:{/* PITCH SPIRAL: each repeat is pitch-shifted (Mod picks the interval), so echoes climb or fall */
          const ST=[-12,-7,-5,-3,3,5,7,12],ratio=Math.pow(2,ST[Math.min(7,Math.floor(mod*7.999))]/12);
          const al=this.rd(bl,D),ar=this.rd(br,D*1.01);yl=al;yr=ar;
          const sl=this.psL.run(al,ratio),sr2=this.psR.run(ar,ratio);this.lp[0]=sl+(this.lp[0]-sl)*lpA;this.lp[1]=sr2+(this.lp[1]-sr2)*lpA;
          bl[this.w]=Math.tanh(xl+this.lp[1]*fb);br[this.w]=Math.tanh(xr+this.lp[0]*fb);break}
        case 4:{/* STUTTER: at each slice (Time, clock-synced) it may lock onto the last slice and repeat it;
                   Feedback = chance, Mod = tape-stop pitch drop while repeating */
          bl[this.w]=xl;br[this.w]=xr;this.seg++;
          if(this.seg>=D){this.seg=0;this.rep=this.rand()<fb;if(this.rep){this.rs=D;this.rr=1;this.rpos=0}}
          if(this.rep){this.rr=Math.max(.05,this.rr-mod*mod*4/sr);this.rpos+=this.rr;const dd=this.rs+this.seg-this.rpos;
            const e=Math.min(1,this.rpos/64,(D-this.seg)/64);yl=this.rd(bl,dd)*e;yr=this.rd(br,dd)*e}else{yl=xl;yr=xr}break}
        case 5:{/* ENSEMBLE: three BBD-style voices, 120 degrees apart, slow + fast LFO */
          const rate=.3+c.fx1time*4;for(let v=0;v<3;v++){this.ph[v]+=rate/sr;const s=Math.sin(6.2832*(this.ph[v]+v/3)),f=Math.sin(6.2832*(this.ph[v]*9.3+v/3));
            const dd=(7+v*1.7+s*mod*5+f*mod*.4)*.001*sr;const m=(this.rd(bl,dd)+this.rd(br,dd))*.5;yl+=m*(v===0?1:v===1?.3:.8);yr+=m*(v===0?.3:v===1?1:.8)}
          yl*=.55;yr*=.55;bl[this.w]=xl;br[this.w]=xr;break}
        case 6:{/* JET FLANGER: through-zero (wet sweeps either side of a 3 ms delayed dry) with signed feedback */
          this.ph[0]+=(.02+c.fx1time*2)/sr;const s=.5+.5*Math.sin(6.2832*this.ph[0]),z=.003*sr,dd=Math.max(2,z*(.05+s*1.9*(.3+.7*mod)));
          const wl=this.rd(bl,dd),wr=this.rd(br,dd+(width*z*.5)),dl=this.rd(bl,z),dr=this.rd(br,z),fbk=(fb*2-1)*.92;
          bl[this.w]=xl+wl*fbk;br[this.w]=xr+wr*fbk;yl=(dl-wl)*.6+dl*.4;yr=(dr-wr)*.6+dr*.4;break}
        case 7:{/* BARBERPOLE: frequency shifter (Hilbert) in a delay loop: endless rising/falling spirals */
          const hzS=(mod-.5)*2*Math.max(1,Math.abs(mod-.5)*2*300);this.fsp+=hzS/sr;this.fsp-=Math.floor(this.fsp);
          const co=Math.cos(6.2832*this.fsp),si=Math.sin(6.2832*this.fsp);
          const dl=this.rd(bl,D),dr=this.rd(br,D*1.01),il=xl+dl*fb,ir=xr+dr*fb;
          const [a1,b1]=this.hil(il,0),[a2,b2]=this.hil(ir,17);yl=a1*co-b1*si;yr=a2*co-b2*si;
          this.lp[0]=yl+(this.lp[0]-yl)*lpA;this.lp[1]=yr+(this.lp[1]-yr)*lpA;bl[this.w]=Math.tanh(this.lp[0]);br[this.w]=Math.tanh(this.lp[1]);yl=this.lp[0];yr=this.lp[1];break}
        default:{/* GRAIN CLOUD: 6 grains from the last Time window, random pitch (Mod), density (Feedback) */
          bl[this.w]=xl+this.lp[0]*.3*fb;br[this.w]=xr+this.lp[1]*.3*fb;
          for(const G of this.g){if(G.pos>=G.len){if(this.rand()<.02+fb*.3){G.len=(.03+this.rand()*.12)*sr;G.pos=0;G.p=4+this.rand()*D;
                const ST=[0,0,12,-12,7,19];G.rate=Math.pow(2,(mod>.15?ST[Math.floor(this.rand()*Math.min(6,1+mod*6))]:0)/12+(this.rand()-.5)*mod*.04);G.pan=this.rand()}else continue}
            G.pos++;const w=Math.sin(3.14159265*G.pos/G.len),dd=G.p+G.pos*(1-G.rate),s=(this.rd(bl,Math.max(2,dd))+this.rd(br,Math.max(2,dd)))*.5*w;yl+=s*(1-G.pan);yr+=s*G.pan}
          yl*=.7;yr*=.7;this.lp[0]=yl+(this.lp[0]-yl)*lpA;this.lp[1]=yr+(this.lp[1]-yr)*lpA;yl=this.lp[0];yr=this.lp[1]}}
      this.w=(this.w+1)%N;
      if(!(yl===yl))yl=0;if(!(yr===yr))yr=0;
      /* Stutter replaces the signal; the others blend wet over a mostly-kept dry */
      if(ty===4){L[i]=xl+(yl-xl)*mix;R[i]=xr+(yr-xr)*mix}else{L[i]=xl*(1-mix*.5)+yl*mix;R[i]=xr*(1-mix*.5)+yr*mix}}}
}
class MutSpace{
  /* Horizon mode recipes: clean[] / warped[] line ratios, feedback permutation, density blend, diffusion,
     injection + output taps, loop ceiling, loop filters, modulation, saturation, gains, on-beat echoes */
  static MODES=[
    ['Room',[.5,.375,.333,.25,.2,.167,.125,.1],[.5,.437,.391,.344,.307,.271,.244,.217],[1,0,3,2,5,4,7,6],.85,1,.75,1,0,0,.96,40,6000,.8,.4,1,.5,2.2,0],
    ['Hall',[1,.75,.667,.5,.375,.333,.25,.188],[1,.873,.781,.687,.613,.541,.487,.433],[1,0,3,2,5,4,7,6],.75,1,.7,1.6,0,0,.995,40,8500,.5,.9,1,.5,2,0],
    ['Halo',[1,.75,.667,.5,.375,.333,.25,.188],[1,.873,.781,.687,.613,.541,.487,.433],[0,1,2,3,4,5,6,7],0,.55,.35,2,0,0,.995,30,0,.25,2.5,1,.5,1.7,0],
    ['Swell',[1,.97,.5,.49,.75,.74,.25,.245],[.93,1,.71,.66,.83,.78,.59,.55],[6,7,0,1,2,3,4,5],.2,.85,.65,2.5,1,1,.995,40,9000,.35,1.5,1,.6,2.2,0],
    ['Abyss',[1,.99,.75,.74,.875,.86,.625,.61],[.97,1,.89,.85,.94,.91,.81,.77],[6,7,0,1,2,3,4,5],.4,1,.75,5,1,1,1.01,50,6500,.12,3.5,1,.6,1.8,0],
    ['EchoVerb',[1,1,.5,.5,.25,.25,.125,.125],[1,1,.37,.41,.29,.23,.17,.13],[0,1,3,2,5,4,7,6],0,.8,.5,1.5,2,2,.99,40,9000,.4,1,1,.7,1,1],
    ['Orbit',[1,1,.5,.5,.25,.25,.125,.125],[1,1,.31,.27,.19,.16,.11,.07],[0,1,2,3,4,5,6,7],0,.6,.4,2,2,2,1.01,25,0,.2,.6,1,.7,1,1],
    ['Prism',[1,.5,.75,.25,.875,.375,.625,.125],[1,.618,.809,.382,.927,.472,.705,.236],[7,0,1,2,3,4,5,6],0,.7,.3,1,4,0,.99,30,0,.3,.5,1,.7,1.1,1],
    ['Pong',[1,1,.5,.5,.25,.25,.125,.125],[1,.75,.33,.29,.21,.17,.12,.09],[1,0,3,2,5,4,7,6],0,.6,.3,.8,3,2,.99,60,7000,.3,.4,1,.8,1,1],
    ['Dub',[1,.75,.5,.375,.25,.188,.125,.094],[1,.667,.41,.33,.23,.17,.13,.09],[0,1,3,2,5,4,7,6],0,.5,.25,.8,2,2,1.12,120,3200,.45,1.2,2.5,.7,1,1],
    ['Shimmer Up',[1,.75,.667,.5,.375,.333,.25,.188],[1,.873,.781,.687,.613,.541,.487,.433],[1,0,3,2,5,4,7,6],.75,1,.7,2,0,0,.995,120,9000,.3,1.2,1,.5,2,0],
    ['Shimmer Down',[1,.75,.667,.5,.375,.333,.25,.188],[1,.873,.781,.687,.613,.541,.487,.433],[1,0,3,2,5,4,7,6],.75,1,.7,2,0,0,.995,40,5000,.3,1.2,1,.5,2,0],
    ['Black Hole',[1,.99,.75,.74,.875,.86,.625,.61],[.97,1,.89,.85,.94,.91,.81,.77],[6,7,0,1,2,3,4,5],.6,1,.85,5,1,1,1.02,60,4500,.08,6,1.2,.6,1.8,0]];
  static DIV=[.125,1/6,.25,1/3,.375,.5,2/3,.75,1,4/3,1.5,2,3];
  constructor(sr){this.sr=sr;this.LEN=65536;this.lines=[];for(let i=0;i<8;i++)this.lines.push(new Float32Array(this.LEN));this.w=0;
    this.dif=[];for(let i=0;i<8;i++)this.dif.push(new Float32Array(4096));this.dw=0;this.dlen=new Int32Array(8);
    this.len=new Float32Array(8);this.lenT=new Float32Array(8);this.gain=new Float32Array(8);this.hp=new Float32Array(8);this.lp=new Float32Array(8);
    this.mat=new Float32Array(64);this.inL=new Float32Array(8);this.inR=new Float32Array(8);this.oL=new Float32Array(8);this.oR=new Float32Array(8);
    this.s=[0,.7071];this.co=[1,.7071];this.x=new Float32Array(8);this.f=new Float32Array(8);this.ohp=[0,0];this.olp=[0,0];this.ps=new MutPShift();this.shim=0;this.mode=-1;this.key=''}
  clear(){for(const l of this.lines)l.fill(0);for(const d of this.dif)d.fill(0);this.hp.fill(0);this.lp.fill(0);this.ohp=[0,0];this.olp=[0,0];this.ps.clear();this.shim=0}
  rot8(x,c,s){for(let len=1;len<8;len<<=1)for(let i=0;i<8;i+=len<<1)for(let j=i;j<i+len;j++){const a=x[j],b=x[j+len];x[j]=c*a+s*b;x[j+len]=c*b-s*a}}
  setup(c,d){const M=MutSpace.MODES[this.mode],sr=this.sr,dens=c.fx2dens,warp=c.fx2warp,fbk=c.fx2fb,mod=c.fx2mod;
    const tms=d.fx2sync?60000/Math.max(40,d.bpm||170)*MutSpace.DIV[Math.min(12,Math.floor(c.fx2time*12.999))]:10+Math.pow(c.fx2time,1.6)*1240;
    const T=Math.min(this.LEN-1600,tms*.001*sr);
    for(let i=0;i<8;i++)this.lenT[i]=Math.max(16,T*(M[1][i]+(M[2][i]-M[1][i])*warp));
    const blend=M[4]+(M[5]-M[4])*dens,th=blend*.78539816,cs=Math.cos(th),sn=Math.sin(th);this.mat.fill(0);
    for(let i=0;i<8;i++){const e=new Float32Array(8);e[i]=1;this.rot8(e,cs,sn);const j=M[3][i];for(let r=0;r<8;r++)this.mat[j*8+r]+=e[r]}
    const k=1-fbk,fb=d.fx2freeze?1:M[10]*(1-k*Math.sqrt(k)),lref=Math.max(...this.lenT);
    for(let i=0;i<8;i++)this.gain[i]=fb<=0?0:Math.pow(fb,this.lenT[i]/lref);
    this.hpA=1-Math.exp(-6.2832*M[11]/sr);this.lpA=M[12]>0&&!d.fx2freeze?1-Math.exp(-6.2832*M[12]/sr):1;
    this.difG=M[6]*dens;this.difMix=M[18]?dens:1;
    const base=[4.77,3.59,12.73,9.3],ds=M[7];for(let q=0;q<4;q++){this.dlen[q]=Math.min(4000,Math.floor(base[q]*ds*sr*.001));this.dlen[q+4]=Math.min(4000,Math.floor(base[q]*ds*1.13*sr*.001))}
    const rate=M[13]*(.5+mod);this.lk=6.2832*rate/sr;this.mdep=mod*mod*M[14]*sr*.001*Math.min(1,.5/Math.max(.05,rate));
    this.inL.fill(0);this.inR.fill(0);this.oL.fill(0);this.oR.fill(0);const sa=[1,-1,1,-1],sb=[1,1,-1,-1];
    switch(M[8]){case 0:for(let p=0;p<4;p++){this.inL[2*p]=.5*sa[p];this.inR[2*p+1]=.5*sb[p]}break;case 1:case 2:this.inL[0]=1;this.inR[1]=1;break;case 3:this.inL[0]=.5;this.inR[0]=.5;break;default:this.inL[0]=1;this.inR[4]=1}
    switch(M[9]){case 0:for(let p=0;p<4;p++){this.oL[2*p]=.5*sb[p];this.oR[2*p+1]=.5*sa[p]}break;
      case 1:{const w=[.12,.35,.65,1];for(let p=0;p<4;p++){this.oL[2*p]=w[p]*.75*sa[p];this.oR[2*p+1]=w[p]*.75*sb[p]}break}
      default:this.oL[0]=1;this.oR[1]=1;for(let i=2;i<8;i++){this.oL[i]=i%2?0:.15;this.oR[i]=i%2?.15:0}}
    this.drive=M[15];this.inG=M[16];this.outG=M[17];
    this.tone=c.fx2tone;this.ohpA=this.tone>0?1-Math.exp(-6.2832*(20+this.tone*this.tone*900)/sr):0;this.olpA=this.tone<0?1-Math.exp(-6.2832*(20000*Math.pow(.04,-this.tone))/sr):1;
    this.shimR=this.mode===10?2:this.mode===11?.5:this.mode===12?.5:0;this.shimAmt=this.mode===12?.25:mod*.6+.15}
  process(L,R,n,c,d){const md=d.fx2mode|0,mix=c.fx2mix;if(md===0||mix<.001){if(this.mode!==-1){this.clear();this.mode=-1}return}
    const m=md-1;if(m!==this.mode){this.clear();this.mode=m;this.setup(c,d);this.len.set(this.lenT)}
    this.setup(c,d);const LEN=this.LEN,lines=this.lines,x=this.x,f=this.f,mat=this.mat,frz=d.fx2freeze?0:1,satI=this.drive,satO=1/this.drive;
    for(let i=0;i<n;i++){const dl=L[i],dr=R[i];
      /* input diffusion: 4 allpasses per side */
      let al=dl*this.inG*frz,ar=dr*this.inG*frz;const g=this.difG;
      if(g>.001){const dw=this.dw;for(let q=0;q<4;q++){const bl=this.dif[q],br=this.dif[q+4],zl=bl[(dw-this.dlen[q])&4095],zr=br[(dw-this.dlen[q+4])&4095];
          const yl=zl-g*al,yr=zr-g*ar;bl[dw]=al+g*yl;br[dw]=ar+g*yr;al=yl;ar=yr}this.dw=(dw+1)&4095;
        al=dl*this.inG*frz+(al-dl*this.inG*frz)*this.difMix;ar=dr*this.inG*frz+(ar-dr*this.inG*frz)*this.difMix}
      if(this.shimR){const sh=this.ps.run(this.shim,this.shimR)*this.shimAmt;al+=sh;ar+=sh}
      /* LFOs (magic circle) */
      for(let k=0;k<2;k++){const kk=this.lk*(k?1.37:1);this.s[k]+=kk*this.co[k];this.co[k]-=kk*this.s[k]}
      const ms=[this.s[0],this.s[1],this.co[0],this.co[1]];
      let wl=0,wr=0;
      for(let j=0;j<8;j++){this.len[j]+=(this.lenT[j]-this.len[j])*.0004;const dd=this.len[j]+(j<4?1:-1)*ms[j&3]*this.mdep,r=this.w-dd+LEN,ii=Math.floor(r),fr=r-ii,ln=lines[j];
        const v=ln[ii&(LEN-1)]+(ln[(ii+1)&(LEN-1)]-ln[ii&(LEN-1)])*fr;wl+=this.oL[j]*v;wr+=this.oR[j]*v;
        let y=v*this.gain[j];this.hp[j]+=(y-this.hp[j])*this.hpA;y-=this.hp[j];this.lp[j]+=(y-this.lp[j])*this.lpA;x[j]=this.lp[j]}
      for(let r=0;r<8;r++){let a=0;for(let j=0;j<8;j++)a+=mat[j*8+r]*x[j];f[r]=a+this.inL[r]*al+this.inR[r]*ar}
      for(let j=0;j<8;j++){const q=f[j]*satI;lines[j][this.w]=(q>3?1:q<-3?-1:q*(27+q*q)/(27+9*q*q))*satO}
      this.w=(this.w+1)&(LEN-1);this.shim=(wl+wr)*.5;
      this.ohp[0]+=(wl-this.ohp[0])*this.ohpA;this.ohp[1]+=(wr-this.ohp[1])*this.ohpA;wl-=this.ohp[0];wr-=this.ohp[1];
      this.olp[0]+=(wl-this.olp[0])*this.olpA;this.olp[1]+=(wr-this.olp[1])*this.olpA;wl=this.olp[0]*this.outG;wr=this.olp[1]*this.outG;
      if(!(wl===wl)||!(wr===wr)){this.clear();wl=wr=0}
      L[i]=dl*(1-mix)+wl*mix;R[i]=dr*(1-mix)+wr*mix}}
}
