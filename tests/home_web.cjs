// Isolated test browser, no external pages, real credentials or device access.
const {chromium}=require('playwright'), fs=require('node:fs'),path=require('node:path');
const assert=require('node:assert/strict');
const lan=true,pair=true,station=true,connect=true;
const root=path.join(__dirname,'../web'),html=fs.readFileSync(path.join(root,'index.html'));
(async()=>{
 const channel=process.argv.includes('--chrome')?'chrome':process.platform==='win32'?'msedge':undefined;
 const browser=await chromium.launch({headless:true,channel,args:['--mute-audio','--disable-background-networking']});
 try{
 for(const [width,height,locale] of [[390,844,'zh-CN'],[1366,880,'en-US'],[320,780,'en-US']]){
  const page=await browser.newPage({viewport:{width,height},locale});
  page.setDefaultTimeout(4200);
  const errors=[],actions=[];
  let offline=false;
  let state={mode:0,gateway:0,visits:0,channel:0,v:pair?'0902':station?'0901':connect?'0900':'0800',ap:1,ip:'0.0.0.0',usb:1,db:-6,mic:0,mute:1,cam:0,found:0,people:0,x:0,y:0,width:0,reverse:0,frames:0,ms:0,camError:0,fault:0,face:0,phase:0,joint:0,checked:0,enabled:0,driven:0,progress:0,result:0,seq:0,move:0,spans:[0,0,0,0,0,0],audio:0,busy:0,packets:0,heap:50000};
  page.on('dialog',d=>d.accept());page.on('pageerror',e=>errors.push(String(e)));
  await page.route('**/*',async route=>{
   const req=route.request(),url=new URL(req.url()),cmd=req.postData();
   if(url.host!=='otto.test'){errors.push(url.host);return route.abort()}
   if(url.pathname==='/')return route.fulfill({contentType:'text/html; charset=utf-8',body:html,headers:{
    'Content-Security-Policy':"default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self' ws://otto.test; frame-ancestors 'none'; base-uri 'none'; form-action 'none'"
   }});
   if(url.pathname==='/pair')return route.fulfill({status:cmd==='000111'?200:403,json:{token:'a'.repeat(32)}});
   if(req.headers()['x-otto']!=='a'.repeat(32))return route.fulfill({status:403,json:{}});
   if(offline)return route.abort();
   if(url.pathname==='/networks')return route.fulfill({json:{items:[['客厅 <img src=x onerror=alert(1)>',-52],['fixture',-64]]}});
   if(url.pathname==='/state')return route.fulfill({json:state});
   if(url.pathname==='/act'){
    actions.push(cmd);
    if(cmd==='browser')state.radio=5;
    if(cmd==='bridge')state.radio=2;
    if(cmd==='endbridge')state.radio=0;
    if(cmd==='on')Object.assign(state,{cam:1,people:1,found:1,x:36,frames:16,ms:120});
    if(cmd==='off'||cmd==='stop')Object.assign(state,{cam:0,people:0,found:0,x:0});
    if(cmd==='louder')state.db=-5;
    if(cmd==='restore')state.db=-6;
   }else if(url.pathname==='/join'){
    assert.equal(cmd,'1\nfixture\nexamplekey');state.ap=lan?1:0;state.ip='192.0.2.2';state.gateway=1;state.channel=6
   }else errors.push(url.pathname);
   return route.fulfill({json:{}})
  });
  await page.routeWebSocket('**/pcm',socket=>socket.onMessage(data=>{
    if(typeof data==='string'){assert.equal(data.length,32);socket.send('OK')}
    else{assert.equal(data.length,320);socket.send(data)}
  }));
  await page.goto('http://otto.test/');
  const click=s=>page.locator(s).click(), check=async name=>{
   const overflow=await page.evaluate(()=>document.documentElement.scrollWidth-innerWidth);
   assert.ok(overflow<=1,name+' overflow '+overflow+' width '+width);
  };
  await check('pair');
  for(const pin of ['000000','000111']){
   await page.fill('#pin',pin);await click('#pairForm button');
   await page.waitForSelector(pin==='000000'?'#loginError:not(:empty)':'#camera:enabled')
  }
  assert.equal(await page.locator('#motion option').count(),31);
  await check('home');
  await click('#faces button:nth-child(3)');await click('#camera');
  await page.waitForFunction(()=>document.getElementById('fps').textContent.includes('120 ms'));
  await click('#camera');await page.waitForFunction(()=>document.getElementById('fps').textContent.includes('GC2145'));
  await click('[data-act=louder]');await page.waitForFunction(()=>document.getElementById('db').textContent.startsWith('-5'));
  await click('[data-act=restore]');
  await click('[data-page=body]');await check('motion');
  assert.ok(await page.isDisabled('#arms'));assert.ok(await page.isDisabled('#practice'));
  await click('[data-page=voice]');await check('voice');
  await click('#soundTest');await page.waitForFunction(()=>document.querySelector('#audioStats').textContent.includes('↑'));
  await click('#soundTest');
  await click('[data-page=settings]');await page.waitForSelector('#nearby button');assert.equal(await page.locator('#nearby img').count(),0);await check('settings');
  await click('#manual');await page.fill('#ssid','example');
  await click('#nearby button:nth-child(2)');assert.equal(await page.inputValue('#ssid'),'fixture');
  assert.equal(await page.isChecked('#remember'),false);await page.check('#remember');await page.fill('#key','examplekey');await click('#joinButton');
  if(lan){
   if(station){
    assert.match(html.toString(),/热点会自动关闭/);
    assert.ok(!actions.includes('homeonly'));
   }else{
    await page.waitForSelector('#staOnly:visible');await click('#staOnly');
    await page.waitForTimeout(200);assert.equal(actions.pop(),'homeonly');
   }
   state.mode=3;state.ap=0;state.visits=1
  }
  await page.waitForSelector('#join',{state:'hidden'});
  if(lan){await click('#staOnly');await page.waitForTimeout(200);assert.equal(actions.pop(),'hotspot')}
  assert.equal(await page.inputValue('#key'),'');
  await click('[data-page=voice]');assert.ok(await page.isDisabled('#soundTest'));
  if(connect){
   await click('#tabLink');await page.waitForFunction(()=>document.getElementById('tabLink').textContent.match(/停止|Stop/));
   assert.equal(actions.pop(),'browser');assert.ok(await page.isHidden('#bridge'));
   if(pair){
    assert(await page.isHidden('#approve'));
    state.attempt=32;state.radio=8;
    await page.waitForSelector('#approve:enabled');
    await check('approve');
    await click('#approve');await page.waitForTimeout(210);
    assert.equal(actions.pop(),'approve 32');
   }
   state.radio=6;state.audio=1;
   await page.waitForFunction(()=>document.getElementById('tabState').textContent.match(/加密|Encrypted/));
   await click('#tabLink');await page.waitForTimeout(210);assert.equal(actions.pop(),'endbridge');
   state.audio=0;
  }
  if(pair){assert(await page.isHidden('#approve'));await click('#legacy summary')}
  await click('#bridge');await page.waitForFunction(()=>document.getElementById('bridge').textContent.match(/停止|Stop/));
  assert.equal(actions.pop(),'bridge');await click('#bridge');await page.waitForTimeout(210);assert.equal(actions.pop(),'endbridge');
  await click('#panic');await page.waitForTimeout(160);
  assert.deepEqual(actions,['face 3','on','off','louder','restore','stop']);
  await click('#language');offline=true;
  await page.waitForSelector('#pairing',{timeout:6200});assert.deepEqual(errors,[]);
  offline=false;await page.fill('#pin','000111');await click('#pairForm button');
  await page.waitForSelector('#camera:enabled');await click('[data-page=settings]');await click('#leave');
  await page.waitForSelector('#pairing');assert.equal(actions.at(-1),'leave');
  console.log(width,locale,'PASS pairing, controls, lock, PCM, LAN, disconnect, layout');
  await page.close();
 }
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
