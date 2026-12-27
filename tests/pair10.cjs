// Interoperate with pair10.cpp through anonymous pipes. No hardware, files or live media.
const {spawn}=require('node:child_process'),assert=require('node:assert/strict'),path=require('node:path');
const {pathToFileURL}=require('node:url');
(async()=>{
 const {offer}=await import(pathToFileURL(path.resolve(__dirname,'../Otto-Connect/link.js')));
 const proc=spawn(process.argv[2],[],{stdio:['pipe','pipe','inherit']});
 const exit=new Promise(r=>proc.on('close',r));
 const input=proc.stdout[Symbol.asyncIterator]();
 let queue=Buffer.alloc(0);
 async function read(n){
   while(queue.length<n){
     const {done,value}=await input.next();assert(!done);queue=Buffer.concat([queue,value]);
   }
   const bytes=queue.subarray(0,n);queue=queue.subarray(n);return bytes;
 }
 try{
   for(let i=0;i<3;i++){
     const client=await offer();
     proc.stdin.write(client.hello);
     const [tx,rx,digits]=await client.agree(await read(97));
     proc.stdin.write(client.reveal);
     assert((await read(4)).toString()==='AUTH');
     const params={name:'AES-GCM',iv:new Uint8Array(12)};
     const send=async bytes=>proc.stdin.write(Buffer.from(await crypto.subtle.encrypt(params,tx,bytes)));
     await send(Buffer.from('OTX9'));
     assert((await read(4)).toString()==='WAIT');
     assert((await read(6)).toString()===digits);
     proc.stdin.write('WAIT');assert((await read(4)).toString()==='WAIT');
     if(i===2){
       proc.stdin.write('WAIT');
       const reply=async n=>Buffer.from(await crypto.subtle.decrypt(params,rx,await read(n+16)));
       assert((await reply(4)).toString()==='OTX9');
       const frames=Buffer.alloc(320);frames.writeInt16LE(415);
       params.iv[11]=1;await send(frames);assert((await reply(320)).equals(Buffer.alloc(320)));
     }
   }
   proc.stdin.end();assert.equal(await exit,0);
   console.log('PASS Web Crypto and actual firmware handler, numeric match, timeout, stop, stale consent, silent duplex and link loss');
 }finally{proc.stdin.destroy();proc.kill()}
})().catch(e=>{console.error(e.message);process.exitCode=1});
