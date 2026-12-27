// Only this self-contained function runs in the site's top-level document.
// Its only argument is local WebRTC negotiation data. No DOM, secrets, cookies or page text.
export async function routeVoice(offer,origin){
  if(window!==window.top||location.protocol!=='https:'||location.origin!==origin)return {error:'site'};
  const devices=navigator.mediaDevices;
  const permission=await navigator.permissions.query({name:'microphone'});
  if(permission.state!=='granted')return {error:'permission'};
  const saved=Object.getOwnPropertyDescriptor(devices,'getUserMedia');
  const original=devices.getUserMedia;
  const pc=new RTCPeerConnection({iceServers:[]});
  const tracks=new Set();
  if(typeof MediaStreamTrackGenerator!=='function'||typeof AudioData!=='function'){
    pc.close();return {error:'rtc'};
  }
  const source=new MediaStreamTrackGenerator({kind:'audio'});
  const writer=source.writable.getWriter();
  let pts=0;
  let control, tick, closed=false, installed=false, lastPing=Date.now(), previous=-1;
  const denied=()=>new DOMException('Otto microphone unavailable','NotAllowedError');
  function cleanup(){
    if(closed)return;
    closed=true;
    if(installed&&devices.getUserMedia===request){
      if(saved)Object.defineProperty(devices,'getUserMedia',saved);
      else delete devices.getUserMedia;
    }
    clearInterval(tick);
    window.removeEventListener('pagehide',cleanup);
    permission.removeEventListener('change',cleanup);
    for(const t of tracks)t.stop();
    tracks.clear();
    writer.abort().catch(()=>{});
    source.stop();
    pc.close();
  }
  function signal(){
    if(!control||control.readyState!=='open')return;
    for(const t of tracks)if(t.readyState!=='live')tracks.delete(t);
    const on=Array.from(tracks).some(t=>t.enabled)?1:0;
    if(on!==previous){control.send(on?'mic:on':'mic:off');previous=on}
  }
  async function request(options){
    if(!options?.audio)return original.call(devices,options);
    if(options.video||closed||permission.state!=='granted'||source?.readyState!=='live'||control?.readyState!=='open')throw denied();
    const audio=source.clone();
    tracks.add(audio);
    signal();
    return new MediaStream([audio]);
  }
  function install(){
    if(installed||closed||!source||control?.readyState!=='open')return;
    if(permission.state!=='granted'||devices.getUserMedia!==original)return cleanup();
    Object.defineProperty(devices,'getUserMedia',{value:request,writable:true,configurable:true});
    installed=true;
    control.send('ready');
    signal();
  }
  window.addEventListener('pagehide',cleanup,{once:true});
  permission.addEventListener('change',cleanup,{once:true});
  pc.onconnectionstatechange=()=>{
    if(['closed','failed','disconnected'].includes(pc.connectionState))cleanup()
  };
  pc.ondatachannel=({channel})=>{
    control=channel;
    control.binaryType='arraybuffer';
    control.onclose=cleanup;
    control.onmessage=({data})=>{
      if(data instanceof ArrayBuffer){
        if(data.byteLength!==320||closed||permission.state!=='granted')return cleanup();
        signal();
        if(!previous)return;
        const audio=new AudioData({format:'s16',numberOfFrames:160,numberOfChannels:1,sampleRate:16000,
          timestamp:pts,data,transfer:[data]});
        pts+=10000;
        writer.write(audio).catch(cleanup).finally(()=>audio.close());
        return;
      }
      if(data==='stop'){control.send('removed');cleanup()}
      if(data==='ping'){lastPing=Date.now();signal();control.send('pong')}
    };
    control.onopen=install;install();
  };
  tick=setInterval(()=>{if(Date.now()-lastPing>14000)cleanup();else signal()},300);
  try{
    await pc.setRemoteDescription(offer);
    await pc.setLocalDescription(await pc.createAnswer());
    if(pc.iceGatheringState!=='complete')await new Promise(resolve=>{
      const done=()=>{clearTimeout(timer);pc.onicegatheringstatechange=null;resolve()};
      const timer=setTimeout(done,2200);
      pc.onicegatheringstatechange=()=>{if(pc.iceGatheringState==='complete')done()};
    });
    return {answer:pc.localDescription.toJSON()};
  }catch{cleanup();return {error:'rtc'}}
}

export async function attachMicrophone(session,tab,origin){
  const pc=session.peer=new RTCPeerConnection({iceServers:[]});
  const channel=session.control=pc.createDataChannel('otto');
  session.deliver=frame=>{if(channel.readyState==='open'&&channel.bufferedAmount<3200)channel.send(frame)};
  let ready, lastReply=Date.now();
  const wait=new Promise(resolve=>{ready=resolve});
  channel.onmessage=({data})=>{
    if(data==='ready')ready(true);
    if(data==='mic:on'||data==='mic:off')session.gate(data==='mic:on');
    if(data==='pong')lastReply=Date.now();
    if(data==='removed')session.removed?.();
  };
  channel.onclose=()=>session.fail('closed');
  pc.onconnectionstatechange=()=>{
    if(['disconnected','closed','failed'].includes(pc.connectionState))session.fail('closed');
  };
  await pc.setLocalDescription(await pc.createOffer());
  if(pc.iceGatheringState!=='complete')await new Promise(resolve=>{
    const done=()=>{clearTimeout(timer);pc.onicegatheringstatechange=null;resolve()};
    const timer=setTimeout(done,2200);
    pc.onicegatheringstatechange=()=>{if(pc.iceGatheringState==='complete')done()};
  });
  session.check();
  const [{result}]=await chrome.scripting.executeScript({target:tab,world:'MAIN',func:routeVoice,args:[pc.localDescription.toJSON(),origin]});
  session.check();
  if(!result?.answer)throw Error(result?.error||'rtc');
  await pc.setRemoteDescription(result.answer);
  if(!await Promise.race([wait,new Promise(r=>setTimeout(()=>r(false),6800))]))throw Error('rtc');
  session.check();
  session.beat=setInterval(()=>{
    if(channel.readyState!=='open'||Date.now()-lastReply>9000)return session.fail('closed');
    channel.send('ping');
  },1100);
}
