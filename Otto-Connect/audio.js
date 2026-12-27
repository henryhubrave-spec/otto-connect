// 16 kHz, mono. The audio clock paces both directions even on a quiet tab.
class OttoDuplex extends AudioWorkletProcessor {
  constructor(){
    super();
    this.frame=new Int16Array(160);
    this.n=0;
  }
  process(inputs,outputs){
    const source=inputs[0]?.[0], out=outputs[0][0];
    for(let j=0;j<out.length;j++){
      const x=source?source[j]:0;
      this.frame[this.n++]=Math.min(32767,Math.max(-32768,Math.round(x*32768)));
      if(this.n===160){
        const b=this.frame.buffer;
        this.port.postMessage(b,[b]);
        this.frame=new Int16Array(160);
        this.n=0;
      }
      out[j]=0;
    }
    return true;
  }
}
registerProcessor('otto-duplex',OttoDuplex);
