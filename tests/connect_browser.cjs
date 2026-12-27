// Standalone mock browser with synthetic media. No user profile or network access.
// Playwright intercepts every page request. Only the temporary loopback fixture receives PCM.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),os=require('node:os');
const engine=process.env.OTTO_PLAYWRIGHT_CORE||'playwright-core';
const {chromium}=require(engine),c=require('node:crypto');
const {wsServer}=require(path.join(path.dirname(require.resolve(engine)),'lib/utilsBundle.js'));
const folder=path.resolve(__dirname,'../Otto-Connect');
let expected='',approved=false,reject=false,proofReady=false;
const id='mdfdgbaemjaljkbgkdnlcjbghidajnaj';
const target=process.argv.includes('--second')?'https://voice.example.test/':'https://chatgpt.com/';
let down=0,pk=0,streaming=false,bad=false;
function serve(sock,req){
 assert.equal(req.headers.origin,'chrome-extension://'+id);
 const sha=bytes=>c.createHash('sha256').update(bytes).digest();
 const ec=c.createECDH('prime256v1');
 const challenge=Buffer.concat([ec.generateKeys(),c.randomBytes(32)]);
 let seq=-3,dx,ux,commit;
 sock.on('error',()=>{});
 sock.on('message',data=>{
   if(seq===-3){
     assert.equal(data.subarray(0,4).toString(),'OTP2');
     commit=data.subarray(4);seq++;return sock.send(challenge);
   }
   if(seq===-2){
     assert.equal(data.length,97);assert(sha(data).equals(commit));
     const salt=sha(Buffer.concat([Buffer.from('OttoPair10'),data,challenge]));
     const secret=Buffer.concat([ec.computeSecret(data.subarray(0,65)),Buffer.from('Otto/10!')]);
     const part=(name,n=16)=>Buffer.from(c.hkdfSync('sha256',secret,salt,'Otto/'+name,n));
     dx=part('9/down');ux=part('9/up');
     expected=String(part('10/check',4).readUInt32BE()%1000000).padStart(6,'0');
     seq=0;return sock.send(Buffer.from('AUTH'));
   }
   if(proofReady&&!seq){
     assert.equal(data.toString(),'WAIT');
     if(!approved)return sock.send(Buffer.from('WAIT'));
     if(reject){bad=true;return sock.send(Buffer.alloc(20))}
     const ack=c.createCipheriv('aes-128-gcm',ux,Buffer.alloc(12));
     seq++;return sock.send(Buffer.concat([ack.update('OTX9'),ack.final(),ack.getAuthTag()]));
   }
   const iv=Buffer.alloc(12);iv.writeUInt32BE(seq,8);
   const r=c.createDecipheriv('aes-128-gcm',dx,iv);
   r.setAuthTag(data.subarray(-16));let plain;
   try{plain=Buffer.concat([r.update(data.subarray(0,-16)),r.final()])}
   catch{bad=true;return sock.close()}
   if(seq===0){
     assert.equal(plain.toString(),'OTX9');proofReady=true;return sock.send(Buffer.from('WAIT'));
   }
   else{
     down++;assert.equal(plain.length,320);
     for(let i=0;i<160;i++){
       pk=Math.max(pk,Math.abs(plain.readInt16LE(i*2)));
       plain.writeInt16LE(streaming?Math.round(9000*Math.sin(2*Math.PI*700*i/16000)):0,i*2);
     }
   }
   const t=c.createCipheriv('aes-128-gcm',ux,iv);
   sock.send(Buffer.concat([t.update(plain),t.final(),t.getAuthTag()]));seq++;
 });
}
(async()=>{
 const tmp=fs.mkdtempSync(path.join(os.tmpdir(),'otto-ui-'));
 const ext=path.join(tmp,'ext');fs.cpSync(folder,ext,{recursive:true});
 const server=new wsServer({host:'127.0.0.1',port:0});
 await new Promise(r=>server.once('listening',r));server.on('connection',serve);
 const f=path.join(ext,'link.js');
 fs.writeFileSync(f,fs.readFileSync(f,'utf8').replace("'ws://'+address(ip)+'/connect9'","'ws://127.0.0.1:"+server.address().port+"/connect9'"));
 const manifest=JSON.parse(fs.readFileSync(path.join(ext,'manifest.json')));
 // Permit the harness to exercise the simulated target without a physical toolbar click.
 manifest.host_permissions=[target+'*'];
 fs.writeFileSync(path.join(ext,'manifest.json'),JSON.stringify(manifest));
 let ctx,panel;
 try{
  ctx=await chromium.launchPersistentContext(path.join(tmp,'profile'),{
    channel:'chromium',headless:true,ignoreDefaultArgs:['--mute-audio'], viewport:{width:410,height:704},locale:'zh-CN',
    args:['--disable-extensions-except='+ext,'--load-extension='+ext,'--allowlisted-extension-id='+id,
          '--use-fake-device-for-media-stream','--disable-background-networking',...(process.platform==='linux'&&process.env.PULSE_RUNTIME_PATH?[]:['--disable-audio-output']),'--no-proxy-server',
          '--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1','--autoplay-policy=no-user-gesture-required']});
  ctx.setDefaultTimeout(12000);
  await ctx.route(/^https?:/,route=>route.request().url()===target?route.fulfill({contentType:'text/html',body:'<button id="go">Mock</button>'}):route.abort());
  // Exercise permission prompts and refusal on a mock origin before the granted case.
  const page=ctx.pages()[0];
  await page.goto(target);
  await page.evaluate(()=>{window.saved=navigator.mediaDevices.getUserMedia});
  const worker=ctx.serviceWorkers()[0]||await ctx.waitForEvent('serviceworker');
  assert.equal(worker.url(),'chrome-extension://'+id+'/worker.js');
  const tab=await worker.evaluate(async target=>(await chrome.tabs.query({})).find(t=>t.url===target).id,target);
  panel=await ctx.newPage();
  await panel.goto('chrome-extension://'+id+'/connect.html#'+tab);
  await panel.waitForSelector('#site:visible');
  assert.equal(await panel.textContent('#host'),new URL(target).host);
  await panel.waitForSelector('#recheck:visible');
  assert(await panel.isHidden('#form'));
  assert(/等待|waiting/i.test(await panel.textContent('#help')));
  await ctx.grantPermissions([],{origin:target});
  await panel.click('#recheck');
  await panel.waitForFunction(()=>/阻止|blocked/i.test(document.getElementById('help').textContent));
  assert(await panel.isHidden('#form'));
  assert.equal(server.clients.size,0);
  await ctx.grantPermissions(['microphone'],{origin:target});
  await panel.click('#recheck');
  await panel.waitForSelector('#ip');
  async function pair(mode){
    const prior=down;
    proofReady=approved=false;
    reject=mode==='reject';
    await panel.fill('#ip','192.168.57.1');await panel.check('#agree');await panel.click('#start');
    await panel.waitForSelector('#check:visible,body[data-error]',{timeout:33000});
    assert(await panel.isVisible('#check'));
    assert(proofReady&&expected.length===6&&(await panel.textContent('#digits'))===expected);
    await panel.waitForTimeout(720);
    assert.equal(prior,down);
    assert.equal(await panel.evaluate(()=>localStorage.length),0);
    if(mode==='cancel'){await panel.click('#stop');await panel.waitForSelector('#form');return}
    approved=true;
    await panel.waitForSelector('body[data-live],body[data-error]');
  }
  await panel.click('#lang');
  assert.equal(await panel.textContent('#start'),'Connect this tab');
  assert(await panel.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  await panel.click('#lang');
  assert.equal(await panel.locator('#code').count(),0);
  await pair('normal');
  assert(await panel.isVisible('body[data-live]'));
  assert.equal(await panel.textContent('#digits'),'');
  assert.deepEqual(await panel.evaluate(()=>Object.entries(localStorage)),[['otto.lastIP','192.168.57.1']]);
  assert.equal(await panel.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),true);
  await page.bringToFront();await page.click('#go');
  await page.evaluate(async()=>{
    const context=window.actx=new AudioContext();await context.resume();
    const tone=context.createOscillator();tone.frequency.value=500;
    const gain=context.createGain();gain.gain.value=.06;tone.connect(gain).connect(context.destination);tone.start();
    const mic=window.mic=await navigator.mediaDevices.getUserMedia({audio:true,video:false});
    const analyser=window.analyser=context.createAnalyser();
    const silent=context.createGain();silent.gain.value=0;window.src=context.createMediaStreamSource(mic);
    window.src.connect(analyser).connect(silent).connect(context.destination);
    window.level=()=>{const b=new Float32Array(analyser.fftSize);analyser.getFloatTimeDomainData(b);return Math.max(...b.map(Math.abs))};
  });
  await panel.waitForFunction(()=>document.querySelector('#mic').textContent==='已接入');
  await page.waitForTimeout(550);
  console.log('muted peak',await page.evaluate(()=>window.level()),'frames',down,'outbound peak',pk);
  assert((await page.evaluate(()=>window.level()))<0.004);
  streaming=true;
  await page.waitForTimeout(1000);
  console.log('signal probe',down,pk,await page.evaluate(()=>[window.level(),window.actx.state,window.mic.getTracks().map(t=>[t.muted,t.enabled,t.readyState])]),await panel.evaluate(()=>[document.querySelector('#up').value,document.querySelector('#down').value]));
  await page.waitForFunction(()=>window.level()>.05);
  await page.waitForTimeout(1800);streaming=false;
  await page.waitForFunction(()=>window.level()<.004);
  console.log('synthetic duplex',down,'outbound peak',pk);
  assert(down>150&&pk>1000);
  await panel.click('#stop');
  await page.waitForFunction(()=>navigator.mediaDevices.getUserMedia===window.saved&&window.mic.getAudioTracks()[0].readyState==='ended');
  await page.evaluate(()=>window.actx.close());
  await panel.waitForSelector('#form');
  await panel.reload();await panel.waitForSelector('#site:visible');
  assert.equal(await panel.inputValue('#ip'),'192.168.57.1');
  await panel.click('#forget');assert.equal(await panel.inputValue('#ip'),'');
  await pair('cancel');
  assert.equal(await panel.textContent('#digits'),'');
  await page.waitForFunction(()=>navigator.mediaDevices.getUserMedia===window.saved);
  await pair('reject');
  assert(bad&&await panel.isVisible('body[data-error]'));
  assert.equal(await panel.evaluate(()=>localStorage.length),0);
  assert.equal(await panel.textContent('#digits'),'');
  await page.waitForFunction(()=>navigator.mediaDevices.getUserMedia===window.saved);
  console.log('PASS permission checks, numeric comparison, IP recall/forget, cancel, bad proof, duplex, mute, restoration, layout');
 }catch(e){
   if(panel)console.log('status:',await panel.textContent('#help').catch(()=>'?'));
   throw e;
 }finally{
   if(ctx)await ctx.close();
   for(const sock of server.clients)sock.terminate();server.close();
   if(path.dirname(tmp)===os.tmpdir()&&path.basename(tmp).startsWith('otto-ui-'))fs.rmSync(tmp,{force:true,recursive:true,maxRetries:3});
 }
})().catch(e=>{console.error(e.message);process.exitCode=1});
