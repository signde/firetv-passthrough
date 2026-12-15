import assert from 'node:assert/strict';
import {makePanel} from '../src/overlay/audio.js';
const player = (pid,id=12)=>'ID:'+id+' -- type:android.media.AudioTrack -- u/pid:0/'+pid+' -- state:started -- attr:AudioAttributes: usage=USAGE_MEDIA content=CONTENT_TYPE_MOVIE\n';
const logger = 'Client [0]:\n Codec Type: AUDIO\n Format: vorbis\n PID: 606\nClient [1]:\n Codec Type: AUDIO\n Format: mp4a\n PID: 123\n Input Bitrate: 192 kbps\n';
const route = (fmt,mask='3f',active=1)=>`- Output 701 dump:
 Format: ${fmt}000000
 Channels: ${mask.padStart(8,'0')}
 Stream volume refCount muteCount
 03   0.000  0${active}  00
`;
const panel=makePanel();
const play=(bytes,ms,fmt='09',pid=123,id=12)=>panel(player(pid,id),logger,route(fmt)+route('00','3',0),output=>{
  assert.equal(output,701);
  return {bytes,ms};
});
assert.deepEqual(play(1200,0),['DD out (5.1)','N/A','N/A','N/A']);
assert.equal(play(113200,2000)[2],'~448 kbps');
assert.equal(play(113200,4000)[2],'N/A');
assert.equal(play(0,6000)[2],'N/A');
assert.equal(play(112000,12000)[2],'N/A');
assert.equal(play(224000,14000,'0a')[2],'N/A');
assert.equal(play(384000,16000,'0a')[2],'~640 kbps');
assert.equal(play(544000,18000,'0a',123,13)[2],'N/A');
assert.equal(play(704000,20000,'0a',222,13)[2],'N/A');
assert.deepEqual(panel(player(123),logger,route('00','3')),['mp4a (2.0 out)','N/A','192 kbps','N/A']);
assert.equal(panel(player(222),logger,route('00','3'))[0],'PCM out (2.0)');
assert.deepEqual(panel(player(123),logger,route('0d')),['IEC61937 out','N/A','N/A','N/A']);
assert.equal(panel('',logger,route('09'))[0],'Idle');
assert.equal(panel(player(123)+player(456),logger,route('09'))[0],'Multiple');
assert.equal(panel(player(123),logger,route('09')+route('00'))[0],'Multiple');
assert.equal(panel(player(123),'',route('0a','60f'),()=>null)[0],'DD+ out (5.1)');
console.log('Audio overlay checks passed');
