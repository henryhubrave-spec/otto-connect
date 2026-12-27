import {Radio,address} from './link.js';
import {attachMicrophone} from './voice.js';

const $=id=>document.getElementById(id), id=Number(location.hash.slice(1));
const labels={
  waiting:'准备连接|Ready to pair',
  starting:'正在连接|Connecting',
  ready:'已连接 · 等待语音|Connected · start Voice',
  call:'已接上网页麦克风|Voice input routed',
  off:'已断开|Disconnected',
  issue:'连接未完成|Not connected',
  help:'先结束通话，在手机控制页「声音」开启插件直连。首次填写机身 IP，以后核对即可。|End any call. Enable extension under Sound on your phone. Enter Otto’s IP once and check it on future visits.',
  wait:'正在连接机身，先别按 B。|Connecting to Otto. Wait to press B.',
  verify:'核对 6 位数字|Compare six digits',
  compare:'核对下方数字和机身 CHECK。一致时，在手机「声音」点「数字一致，确认连接」。不一致请停止。|Compare with CHECK on Otto. If identical, tap Numbers match in Sound on your phone within 60 seconds. Otherwise stop.',
  site:'请关闭此窗口。在你信任的 HTTPS 语音网站点击工具栏 Otto 图标。|Close this window and click Otto on a trusted HTTPS voice page.',
  gated:'检查网页麦克风权限|Check site microphone access',
  prompt:'网站正等待麦克风授权。如信任此网站，请回到原网页，在地址栏左侧的网站设置中允许麦克风。若页面需要刷新，请刷新后重新打开插件。|This site is waiting for microphone access. If trusted, allow it in site settings next to the address bar. Reopen Otto if a reload is required.',
  denied:'此网站的麦克风权限被阻止。请在原网页左上方的网站设置里核对麦克风权限。无需更改默认音频设备。|Microphone access is blocked. Check microphone permission in the original tab’s site settings. No change to default devices is needed.',
  permission:'请在信任的网站设置中检查麦克风许可，刷新网页，重新打开插件。|Check microphone permission for this trusted site. Reload the tab and reopen Otto.',
  link:'未连接。请确认使用 0902 固件、同一家庭网络和「开启插件直连」。若浏览器询问本地网络权限，请检查是否允许。|Check firmware 0902, the same home network, local network permission and Enable extension on Otto.',
  timeout:'配对超时。停止机身插件连接后重新开启。|Pairing timed out. Stop and re-enable extension mode on Otto.',
  code:'核对未通过。停止机身插件连接后重新开启。|Verification failed. Stop and re-enable extension mode on Otto.',
  cancel:'配对已取消或过期，请在手机控制页重新开启插件直连。|Pairing cancelled or expired. Enable extension again on your phone.',
  ip:'请只填机身家庭 IPv4 地址。|Enter only Otto’s private IPv4 address.',
  capture:'未取得标签页声音。请结束其他标签录制，关闭此窗口并从语音网页重新打开插件。|Cannot capture audio. Stop other tab recordings. Close this window and reopen from your chat.',
  rtc:'未能建立浏览器内部音频连接。关闭此窗，刷新对话后重试。|Browser audio link failed. Close this window, reload the chat and retry.',
  lag:'音频延迟过高，已断开。请结束网页通话，检查网络，再重新配对。|Audio stalled. End Voice, check Wi-Fi and pair again.',
  closed:'连接已结束。请结束网页通话并确认机身静音。|Link ended. End Voice and check Otto is muted.',
  connected:'在原标签开始语音通话。等这里显示已接入，才轻点 B 说话。未显示接入时请结束通话。|Start Voice in the original tab. Tap B only after this panel reports routed input. End Voice if it does not.',
  talking:'轻点 B，看到绿色声波再说话。结束时先按 B 静音，结束网页语音，再停止插件。|Tap B and speak when Otto shows green waves. To finish, mute with B, end Voice and stop the extension.',
  done:'已停止。请确认机身划线话筒。再次连接时请在手机重新开启插件直连。|Stopped. Check Otto is muted. Enable extension on Otto to reconnect.'
};
let zh=navigator.language.startsWith('zh'), current=null, state='waiting', hint='help';
const tr=s=>s.split('|')[zh?0:1];
const text=k=>tr(labels[k]);
const lastIP='otto.lastIP';
try{
  $('ip').value=address(localStorage.getItem(lastIP)||'');
  $('forget').hidden=false;
}catch{}
$('forget').onclick=()=>{
  try{localStorage.removeItem(lastIP)}catch{return}
  $('ip').value='';$('forget').hidden=true;$('ip').focus();
};
function show(s=state,h=hint){
  state=s;hint=h;
  document.documentElement.lang=zh?'zh-CN':'en';
  $('lang').textContent=zh?'EN':'中文';
  document.querySelectorAll('[data-t]').forEach(n=>n.textContent=tr(n.dataset.t));
  document.body.toggleAttribute('data-live',s==='ready'||s==='call');
  document.body.toggleAttribute('data-error',s==='issue');
  $('status').textContent=text(s);$('help').textContent=text(h);
  $('mic').textContent=s==='call'?tr('已接入|Routed'):tr('等待请求|Waiting');
  $('recheck').hidden=s!=='gated'||h==='site';
  $('form').hidden=!!current||!id||s==='gated';
  $('live').hidden=!current;
  $('check').hidden=s!=='verify';
  if(s!=='verify')$('digits').textContent='';
}
$('lang').onclick=()=>{zh=!zh;show()};
let origin='',documentId='';
$('start').disabled=true;
async function micStatus(){
  const [doc]=await chrome.scripting.executeScript({
    target:{tabId:id,documentIds:[documentId]},world:'MAIN',args:[origin],func:async expected=>{
      if(location.origin!==expected||location.protocol!=='https:'||window!==window.top)return 'site';
      try{return (await navigator.permissions.query({name:'microphone'})).state}
      catch{return 'permission'}
    }
  });
  if(doc?.documentId!==documentId)return 'site';
  return ['prompt','denied','granted','site'].includes(doc.result)?doc.result:'permission';
}
async function preflight(){
  if(current)return;
  $('start').disabled=true;
  try{
    const result=await micStatus();
    if(current)return;
    if(result==='granted'){
      $('start').disabled=false;
      show('waiting','help');
    }else show('gated',result);
  }catch{show('issue','site')}
}
$('recheck').onclick=preflight;
async function identify(){
  if(!id)return show('issue','site');
  try{
    const [doc]=await chrome.scripting.executeScript({target:{tabId:id},func:()=>location.protocol==='https:'?location.origin:''});
    if(!doc?.documentId||!doc.result?.startsWith('https://'))throw Error('site');
    origin=doc.result;documentId=doc.documentId;
    $('host').textContent=new URL(origin).host;
    $('site').hidden=false;
    await preflight();
  }catch{show('issue','site');$('form').hidden=true}
}
show();identify();
function peak(buffer){
  const samples=new Int16Array(buffer);let x=0;
  for(let i=0;i<samples.length;i++)x=Math.max(x,Math.abs(samples[i]));
  return Math.sqrt(x/32768);
}
async function stop(error){
  const s=current;
  if(!s||s.dead)return;
  s.dead=true;clearInterval(s.beat);clearInterval(s.refresh);clearTimeout(s.timeout);
  $('stop').disabled=true;
  s.radio?.close();
  s.capture?.getTracks().forEach(t=>t.stop());
  s.ctx?.close().catch(()=>{});
  if(s.control?.readyState==='open'){
    await new Promise(r=>{s.removed=r;setTimeout(r,180);s.control.send('stop')});
  }
  s.peer?.close();
  current=null;
  $('agree').checked=false;$('stop').disabled=false;
  $('up').value=$('down').value=0;
  if(['prompt','denied','permission'].includes(error))show('gated',error);
  else show(error?'issue':'off',error&&labels[error]?error:error?'closed':'done');
}
$('stop').onclick=()=>stop();
window.addEventListener('pagehide',()=>stop());
chrome.tabs.onRemoved.addListener(tab=>{if(tab===id)window.close()});
chrome.tabs.onUpdated.addListener((tab,info)=>{if(tab===id&&info.status==='loading'&&current)stop('closed')});
async function start(ip){
  const s=current={check(){if(this.dead)throw Error('closed')},
    fail(error){if(current===this)stop(error)},
    gate(enabled){
      if(this.dead)return;
      this.mic=enabled;
      if(this.active)show(enabled?'call':'ready',enabled?'talking':'connected');
    }};
  show('starting','wait');
  s.timeout=setTimeout(()=>s.fail('timeout'),90000);
  let stage='site';
  try{
    s.ctx=new AudioContext({sampleRate:16000,latencyHint:'interactive'});
    await s.ctx.resume();
    const tab=await chrome.tabs.get(id);
    if(!origin||!documentId||!tab.url||new URL(tab.url).origin!==origin)throw Error('site');
    const permission=await micStatus();
    if(permission!=='granted')throw Error(permission);
    s.check();
    stage='capture';
    const token=await chrome.tabCapture.getMediaStreamId({targetTabId:id});
    s.check();
    const capture=await navigator.mediaDevices.getUserMedia({audio:{mandatory:{chromeMediaSource:'tab',chromeMediaSourceId:token}},video:false});
    if(s.dead){capture.getTracks().forEach(t=>t.stop());return}
    s.capture=capture;
    capture.getAudioTracks()[0].onended=()=>s.fail('closed');
    const major=Number(navigator.userAgent.match(/Chrom(?:e|ium)\/(\d+)/)?.[1]);
    if(!(/Linux/.test(navigator.platform)&&major&&major<145)){
      await s.ctx.audioWorklet.addModule('audio.js');s.check();
      s.node=new AudioWorkletNode(s.ctx,'otto-duplex',{channelCount:1,channelCountMode:'explicit',outputChannelCount:[1]});
    }else{
      // Older Chromium builds may leave the worklet request pending. Same tab and gates.
      s.node=s.ctx.createScriptProcessor(256,1,1);
      let frame=new Int16Array(160),used=0;
      s.node.onaudioprocess=e=>{
        if(s.dead||!s.accept)return;
        for(const x of e.inputBuffer.getChannelData(0)){
          frame[used++]=Math.max(-32768,Math.min(32767,Math.round(x*32768)));
          if(used===160){s.accept({data:frame.buffer});used=0;frame=new Int16Array(160)}
        }
      };
    }
    const silent=s.ctx.createGain();silent.gain.value=0;
    s.src=s.ctx.createMediaStreamSource(capture);
    s.src.connect(s.node).connect(silent).connect(s.ctx.destination);
    s.up=s.down=0;
    s.accept=({data})=>{
      if(s.dead||!s.radio)return;
      s.down=Math.max(s.down,peak(data));
      s.radio.push(data);
    };
    if(s.node.port)s.node.port.onmessage=s.accept;
    stage='rtc';
    await attachMicrophone(s,{tabId:id,documentIds:[documentId]},origin);s.check();
    stage='link';
    s.radio=new Radio(e=>s.fail(e),data=>{
      s.up=Math.max(s.up,peak(data));
      if(s.mic)s.deliver(data);
      new Uint8Array(data).fill(0);
    });
    await s.radio.open(ip,digits=>{
      if(s.dead)return;
      $('digits').textContent=digits;show('verify','compare');
    });
    s.check();s.active=true;clearTimeout(s.timeout);
    try{localStorage.setItem(lastIP,ip);$('forget').hidden=false}catch{}
    show(s.mic?'call':'ready',s.mic?'talking':'connected');
    s.refresh=setInterval(()=>{
      $('down').value=s.down;$('up').value=s.up;s.down=s.up=0;
      $('stats').textContent=s.radio.tx+' / '+s.radio.rx;
    },180);
  }catch(e){s.fail(labels[e.message]?e.message:stage)}
}
$('form').onsubmit=e=>{
  e.preventDefault();
  if(current||!id||!origin||!documentId||!$('agree').checked)return;
  let ip;try{ip=address($('ip').value)}catch{return show('issue','ip')}
  $('stats').textContent='0 / 0';
  start(ip);
};
