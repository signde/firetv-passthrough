import Java from 'frida-java-bridge';
import {makePanel} from './audio.js';

// The native position API is optional. The first counter is bytes on direct
// compressed tracks. The second belongs to the DSP and uses different units.
function byteCounter(clock) {
  const lib=Process.findModuleByName('libaudioclient.so');
  const symbol=lib && lib.findExportByName('_ZN7android11AudioSystem17getRenderPositionEiPjS1_');
  if (!symbol) return ()=>null;
  const query=new NativeFunction(symbol,'int',['int','pointer','pointer']);
  const hal=Memory.alloc(8), dsp=Memory.alloc(8);
  return id=>{
    try {
      if (query(id,hal,dsp)!==0) return null;
      return {bytes:hal.readU32(),ms:Number(clock.elapsedRealtime())};
    } catch (_) { return null; }
  };
}
Java.perform(function(){
  const sm=Java.use('android.os.ServiceManager'), pipe=Java.use('android.os.ParcelFileDescriptor');
  const Sys=Java.use('android.os.SystemClock');
  const position=byteCounter(Sys);
  const panel=makePanel();
  const pollFn=new NativeFunction(Module.getGlobalExportByName('poll'),'int',['pointer','uint','int']);
  const readFn=new NativeFunction(Module.getGlobalExportByName('read'),'int',['int','pointer','uint']);
  const data=Memory.alloc(262144), pfd=Memory.alloc(8);
  function dump(name) {
    const binder=sm.getService(name);
    if(!binder)throw Error(name+' missing');
    const fds=pipe.createPipe();
    try{
      const fd=fds[0].getFd();
      binder.dumpAsync(fds[1].getFileDescriptor(),Java.array('java.lang.String',[]));
      fds[1].close();
      pfd.writeS32(fd);pfd.add(4).writeU16(1);
      let used=0;
      const end=Date.now()+160;
      while(used<262144){
        const left=end-Date.now();
        if(left<1||pollFn(pfd,1,left)<1)throw Error(name+' timeout');
        const n=readFn(fd,data.add(used),262144-used);
        if(n<0)throw Error(name+' read');
        if(n===0){
          const result=data.readCString(used);
          if(!result || /Permission Denial|Permission denied/i.test(result))throw Error(name+' unavailable');
          return result;
        }
        used+=n;
      }
      throw Error(name+' over limit');
    } finally{fds[0].close();fds[1].close();}
  }
  const model=Java.use('com.amazon.ssm.multimedia.MultimediaModel');
  const Data=Java.use('com.amazon.ssm.multimedia.MultimediaData');
  const JStr=Java.use('java.lang.String');
  const field=model.class.getDeclaredFields().find(f=>String(f.getType().getName())===Data.$className);
  field.setAccessible(true);
  const keys=['codec','hardware_accelerated','input_bitrate','secure'].map(k=>JStr.$new('ssm_multimedia_audio_'+k));
  const update=model.updateData.overload();

  function read(){
    const audio=dump('audio');
    if(!audio.includes('PlaybackActivityMonitor')&&!audio.includes('u/pid:'))throw Error('no playback state');
    if(!/state:started .*usage=USAGE_(?:MEDIA|GAME)\b/.test(audio))return panel(audio,'','',position);
    let logger='';
    try { logger=dump('amazon_media_codec_logger'); } catch (_) { /* Optional for passthrough. */ }
    return panel(audio,logger,dump('media.audio_policy'),position);
  }
  update.implementation=function(){
    let values;
    try { values=read(); } catch (_) { /* Keep Amazon's values on a failed query. */ }
    update.call(this);
    if (!values) return;
    try {
      const map=Java.cast(field.get(this),Data).getAudioMediaMap();
      keys.forEach((key,i)=>map.put(key,JStr.$new(values[i])));
    } catch (_) { /* Never interrupt the monitor thread. */ }
  };
  console.log("FTAV_SSM_READY");
});
