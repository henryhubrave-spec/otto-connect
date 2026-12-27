// Produce interoperability inputs from synthetic bytes. No session keys or live audio.
const crypto=require('node:crypto'), assert=require('node:assert/strict');
const path=require('node:path');
const {pathToFileURL}=require('node:url');
(async()=>{
 const {address,keys}=await import(pathToFileURL(path.resolve(__dirname,'../Otto-Connect/link.js')));
 for(const bad of ['127.0.0.1','192.168.01.4','192.168.1.1:8001','172.32.1.9','8.8.8.8','10.0.0.256','localhost','192.168.0.1/'])assert.throws(()=>address(bad));
 const salt=Buffer.from(Array.from({length:32},(_,i)=>i));
 const digits='0123456789'.repeat(4);
 const [down]=await keys(Buffer.from(digits),salt);
 const up=crypto.hkdfSync('sha256',Buffer.from(digits),salt,'Otto/9/up',16);
 let result='';
 for(let i=0;i<10;i++){
   const iv=Buffer.alloc(12);iv.writeUInt32BE(i,8);
   const data=i?Buffer.from(Array.from({length:320},(_,j)=>(j+i)%256)):Buffer.from('OTX9');
   const peer=crypto.createCipheriv('aes-128-gcm',up,iv);
   const tx=Buffer.from(await globalThis.crypto.subtle.encrypt({name:'AES-GCM',iv},down,data));
   const rx=Buffer.concat([peer.update(data),peer.final(),peer.getAuthTag()]);
   result+=tx.toString('hex')+' '+rx.toString('hex')+'\n';
 }
 process.stdout.write(result);
})();
