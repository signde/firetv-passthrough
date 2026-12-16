// Android 9 audio policy main format (top byte) and positional output masks.
const formats = {0:'PCM',9:'DD',10:'DD+',11:'DTS',12:'DTS-HD',13:'IEC61937',14:'TrueHD'};
const layouts = {1:'1.0',3:'2.0',7:'3.0',11:'2.1',15:'3.1',51:'4.0',55:'5.0',
  63:'5.1',0x603:'4.0',0x607:'5.0',0x60f:'5.1',0x63f:'7.1'};
function layout(mask) {
  if (!mask || mask >>> 30) return '';
  if (layouts[mask]) return layouts[mask];
  let count = 0;
  for (;mask;mask &= mask-1) count++;
  return count+'ch';
}

function decoderFor(pid, logger) {
  const clients = [];
  for (const part of logger.split(/Client \[\d+\]:/).slice(1)) {
    const row = {};
    for (const line of part.split('\n')) {
      const m = line.match(/^\s*([^:]+):\s*(.*)$/);
      if (m) row[m[1]]=m[2].trim();
    }
    if (row['Codec Type']==='AUDIO' && row.PID===pid && row.Format) clients.push(row);
  }
  return clients.length===1 ? clients[0] : null;
}

function outputs(policy) {
  const result = [];
  for (const block of policy.split(/^- Output /m).slice(1)) {
    const row = block.split(/^- |^Streams dump:/m)[0];
    const id = row.match(/^(\d+) dump:/);
    // Stream 03 (music), positive refCount. Ignore inactive profiles.
    if (!id || !/^\s*03\s+\S+\s+0*[1-9]\d*\s+/m.test(row)) continue;
    const fmt = row.match(/^\s*Format: ([0-9a-fA-F]+)/m);
    const mask = row.match(/^\s*Channels: ([0-9a-fA-F]+)/m);
    if (fmt) result.push({id:Number(id[1]), codec:formats[parseInt(fmt[1],16)>>>24],
      layout:mask ? layout(parseInt(mask[1],16)) : ''});
  }
  return result;
}

// Fire OS direct compressed outputs count bytes (frame size 1). Never divide
// PCM or IEC carrier bytes by elapsed time and present that as a source rate.
export function makePanel() {
  const samples = [];
  let identity;
  return function panel(audio,logger,policy,position) {
    const players = new Map();
    for (const line of audio.split('\n')) {
      const active = line.match(/ID:(\d+).*u\/pid:\d+\/(\d+)\s+-- state:started .*usage=USAGE_(?:MEDIA|GAME)\b/);
      if (active) players.set(active[2],active[1]);
    }
    const [pid] = players.keys();
    const routes = outputs(policy);
    const out = routes.length===1 ? routes[0] : null;
    const direct = players.size===1 && out && out.codec && out.codec!=='PCM' && out.codec!=='IEC61937';
    const key = direct ? [pid,players.get(pid),out.id,out.codec,out.layout].join('/') : '';
    if (key!==identity || !direct) samples.length=0;
    identity=key;
    const unavailable = label=>[label,'N/A','N/A','N/A'];
    if (!players.size) return unavailable('Idle');
    if (players.size!==1 || routes.length>1) return unavailable('Multiple');
    const decoder = decoderFor(pid,logger);
    if (decoder && (!out || !out.codec || out.codec==='PCM')) {
      const label = decoder.Format + (out && out.codec==='PCM' && out.layout ? ' ('+out.layout+' out)' : '');
      return [label,decoder.HW,decoder['Input Bitrate'],decoder.Secure].map(s=>s||'N/A');
    }
    if (!out || !out.codec) return unavailable('Unknown');
    const suffix = out.layout && out.codec!=='IEC61937' ? ' ('+out.layout+')' : '';
    const values = unavailable(out.codec+' out'+suffix);
    if (!direct) return values;
    const current = position(out.id);
    if (!current) { samples.length=0; return values; }
    const prev = samples[samples.length-1];
    if (prev && (current.bytes<=prev.bytes || current.ms-prev.ms>5000 || current.ms<=prev.ms))
      samples.length=0;
    samples.push(current);
    while (samples.length>4) samples.shift();
    const first = samples[0], elapsed = current.ms-first.ms;
    if (elapsed>=1000) {
      const kbps = Math.round((current.bytes-first.bytes)*8/elapsed);
      if (kbps>=16 && kbps<=25000) values[2]='~'+kbps+' kbps';
      else samples.length=0;
    }
    return values;
  };
}
