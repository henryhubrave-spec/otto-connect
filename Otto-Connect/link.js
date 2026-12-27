// Numeric comparison uses fresh keys on each connection. The displayed digits
// are never sent as credentials. PCM starts only after Otto's authenticated reply.
export function address(value){
  const b=value.trim().split('.');
  if(b.length!==4||b.some(x=>!/^(0|[1-9]\d{0,2})$/.test(x)||+x>255))throw Error('ip');
  const [a,n]=b.map(Number);
  if(a===10||(a===192&&n===168)||(a===172&&n>=16&&n<=31))return b.join('.');
  throw Error('ip');
}
const marker=new Uint8Array([79,84,88,57]);
const utf=new TextEncoder();
const ec={name:'ECDH',namedCurve:'P-256'};
const concat=(...chunks)=>{
  const out=new Uint8Array(chunks.reduce((sum,p)=>sum+p.length,0));
  let i=0;for(const p of chunks){out.set(p,i);i+=p.length}
  return out;
};
const digest=async bytes=>new Uint8Array(await crypto.subtle.digest('SHA-256',bytes));
const equals=(buffer,tag)=>buffer.byteLength===tag.length&&utf.encode(tag).every((b,i)=>new Uint8Array(buffer)[i]===b);
export async function keys(data,salt){
  if(!(data instanceof Uint8Array)||data.length!==40||salt.byteLength!==32)throw Error('code');
  let master;
  try{master=await crypto.subtle.importKey('raw',data,'HKDF',false,['deriveKey','deriveBits'])}
  finally{data.fill(0)}
  const key=(dir,op)=>crypto.subtle.deriveKey({name:'HKDF',hash:'SHA-256',salt,info:utf.encode('Otto/9/'+dir)},master,{name:'AES-GCM',length:128},false,[op]);
  const check=await crypto.subtle.deriveBits({name:'HKDF',hash:'SHA-256',salt,info:utf.encode('Otto/10/check')},master,32);
  const digits=String(new DataView(check).getUint32(0)%1000000).padStart(6,'0');
  return Promise.all([key('down','encrypt'),key('up','decrypt'),digits]);
}
export async function offer(){
  const pair=await crypto.subtle.generateKey(ec,false,['deriveBits']);
  const pub=new Uint8Array(await crypto.subtle.exportKey('raw',pair.publicKey));
  const reveal=concat(pub,crypto.getRandomValues(new Uint8Array(32)));
  const hello=concat(utf.encode('OTP2'),await digest(reveal));
  return {hello,reveal,async agree(challenge){
    const peer=new Uint8Array(challenge);
    if(peer.length!==97||peer[0]!==4)throw Error('code');
    const publicKey=await crypto.subtle.importKey('raw',peer.slice(0,65),ec,false,[]);
    const salt=await digest(concat(utf.encode('OttoPair10'),reveal,peer));
    const secret=new Uint8Array(await crypto.subtle.deriveBits({name:'ECDH',public:publicKey},pair.privateKey,256));
    const ikm=concat(secret,utf.encode('Otto/10!'));
    secret.fill(0);
    return keys(ikm,salt);
  }};
}
function params(seq){
  const iv=new Uint8Array(12);
  new DataView(iv.buffer).setUint32(8,seq);
  return {name:'AES-GCM',iv};
}
export class Radio{
  constructor(fail,audio){
    this.tx=0;this.rx=0;this.stage=0;this.fail=fail;this.audio=audio;
    this.sending=Promise.resolve();this.reading=Promise.resolve();
  }
  async open(ip,compare){
    address(ip);
    let attempt=await offer(),digits='';
    if(this.closed)throw Error('closed');
    return new Promise((resolve,reject)=>{
      this.reject=reject;
      this.timer=setTimeout(()=>this.close('timeout'),10000);
      const socket=this.socket=new WebSocket('ws://'+address(ip)+'/connect9');
      socket.binaryType='arraybuffer';
      socket.onopen=()=>socket.send(attempt.hello);
      socket.onerror=()=>this.close('link');
      socket.onclose=()=>this.close(this.stage===2?'cancel':'link');
      socket.onmessage=({data})=>{
        if(!(data instanceof ArrayBuffer)||data.byteLength>336)return this.close('link');
        this.reading=this.reading.then(async()=>{
          if(this.closed)return;
          if(this.stage===0){
            this.stage=1;
            [this.outKey,this.inKey,digits]=await attempt.agree(data);
            if(this.closed){this.inKey=this.outKey=null;return}
            socket.send(attempt.reveal);attempt=null;
          }else if(this.stage===1){
            if(!equals(data,'AUTH'))throw Error('code');
            const proof=await crypto.subtle.encrypt(params(0),this.outKey,marker);
            this.stage=2;
            if(!this.closed)socket.send(proof);
          }else if(this.stage===2){
            if(equals(data,'WAIT')){
              if(digits){
                clearTimeout(this.timer);
                this.timer=setTimeout(()=>this.close('timeout'),62000);
                compare(digits);digits='';
              }
              clearTimeout(this.poll);
              this.poll=setTimeout(()=>{if(!this.closed&&socket.readyState===1)socket.send(utf.encode('WAIT'))},450);
              return;
            }
            if(digits||data.byteLength!==20)throw Error('code');
            clearTimeout(this.poll);
            const proof=new Uint8Array(await crypto.subtle.decrypt(params(0),this.inKey,data));
            if(proof.length!==4||!marker.every((b,i)=>proof[i]===b))throw Error('code');
            if(this.closed)return;
            this.stage=3;clearTimeout(this.timer);
            this.reject=null;
            this.last=performance.now();
            this.watch=setInterval(()=>{if(performance.now()-this.last>1250)this.close('lag')},350);
            resolve();
          }else{
            if(data.byteLength!==336||this.rx>=this.tx)throw Error('order');
            const pcm=await crypto.subtle.decrypt(params(this.rx+1),this.inKey,data);
            if(this.closed)return;
            this.rx++;this.last=performance.now();
            this.audio(pcm);
          }
        }).catch(()=>this.close('code'));
      }
    })
  }
  push(block){
    if(this.closed||this.stage!==3)return;
    if(block.byteLength!==320||this.tx-this.rx>=38||this.socket.bufferedAmount>6400||this.tx>=360000)return this.close('lag');
    const seq=++this.tx;
    this.sending=this.sending.then(async()=>{
      if(this.closed)return;
      const msg=await crypto.subtle.encrypt(params(seq),this.outKey,block);
      if(!this.closed)this.socket.send(msg);
    }).catch(()=>this.close('link'));
  }
  close(error){
    if(this.closed)return;
    this.closed=true;clearTimeout(this.poll);clearTimeout(this.timer);clearInterval(this.watch);
    if(this.socket){
      this.socket.onmessage=this.socket.onerror=this.socket.onclose=this.socket.onopen=null;
      this.socket.close();
    }
    this.inKey=this.outKey=null;
    if(this.reject)this.reject(Error(error||'closed'));
    else if(error)this.fail(error);
  }
}
