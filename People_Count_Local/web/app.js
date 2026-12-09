// A/B diagnostics only. This does not emit crossing events or room counts.
class GateProbe {
  constructor(axis = 'col') { this.axis = axis; this.reset(); }
  emptyResult(message) {
    return {available:false, message, mask:Array(64).fill(false), halves:[0,1].map(() => ({known:false, cells:null, on:null}))};
  }
  reset() {
    this.lastKey = null; this.lastFresh = null; this.boot = null;
    this.parts = [0,1].map(() => ({on:false, lastBusy:null}));
    this.cached = this.emptyResult('Chờ dữ liệu mới và nền đã lấy.');
  }
  setAxis(axis) {
    if (!['row','col'].includes(axis)) throw new RangeError('Trục không hợp lệ.');
    this.axis = axis; this.reset();
  }
  update(edge, now) {
    const f = edge?.frame;
    const arrays = [f?.distance_mm, f?.target_status, f?.nb_target_detected, edge?.background_mm, edge?.background_valid];
    if (!f || ['stale','disconnected','uncalibrated','calibrating'].includes(edge.quality) || edge.background_zones < 40 || arrays.some(x => !Array.isArray(x) || x.length !== 64)) {
      this.reset(); return this.cached;
    }
    const key = `${f.boot_id}:${f.seq}`;
    if (key === this.lastKey) {
      if (now - this.lastFresh > 800) {
        this.parts = [0,1].map(() => ({on:false,lastBusy:null}));
        this.cached = this.emptyResult('Chưa có khung mới; chưa rõ trạng thái A/B.');
      }
      return this.cached;
    }
    if (this.boot !== f.boot_id || this.lastFresh !== null && now - this.lastFresh > 800) {
      this.parts = [0,1].map(() => ({on:false,lastBusy:null}));
    }
    this.boot = f.boot_id; this.lastKey = key; this.lastFresh = now;
    const mask = Array(64).fill(false), statistics = [0,1].map(() => ({background:0, comparable:0, cells:0, tooClose:0}));
    for (let z=0; z<64; z++) {
      const half = (this.axis === 'col' ? z%8 : Math.floor(z/8)) < 4 ? 0 : 1;
      const s = statistics[half], d = f.distance_mm[z], bg = edge.background_mm[z];
      if (edge.background_valid[z] !== true || !Number.isFinite(bg)) continue;
      s.background++;
      const valid = f.nb_target_detected[z] > 0 && [5,9].includes(f.target_status[z]) && Number.isFinite(d) && d >= 20 && d <= 4000;
      if (!valid) continue;
      s.comparable++;
      if (d < 100 && bg-d >= 150) s.tooClose++;
      if (d >= 100 && d <= 1000 && bg-d >= 150) { mask[z] = true; s.cells++; }
    }
    const halves = statistics.map((s,i) => {
      const p = this.parts[i];
      const known = s.tooClose < 5 && s.background >= 16 && s.comparable/s.background >= 0.7;
      if (!known) { p.on=false; p.lastBusy=null; return {known:false,cells:null,on:null}; }
      if (s.cells >= 5) { p.on=true; p.lastBusy=now; }
      else if (p.on && s.cells > 2) p.lastBusy=now;
      else if (p.on && now-p.lastBusy >= 350) p.on=false;
      return {known:true,cells:s.cells,on:p.on};
    });
    const tooClose = statistics.some(s=>s.tooClose>=5);
    this.cached = {available:true,mask,halves,message:tooClose ? 'Có vật quá sát mặt đo (dưới 10 cm). Đặt vật ra khoảng 30–40 cm để căn A/B.' : halves.every(h=>h.known) ? 'Quan sát thứ tự hai vùng khi đi qua. Hướng vào/ra chưa được gán.' : 'Một vùng thiếu ô nền hoặc phép đo; trạng thái vùng đó chưa rõ.'};
    return this.cached;
  }
}
if (typeof module !== 'undefined') module.exports = {GateProbe};

if (typeof document !== 'undefined' && document.getElementById('map')) {
let token = '', busy = false, lastState = null;
const mounted = location.pathname.startsWith('/people/');
const apiBase = new URL('./', location.href);
const gate = new GateProbe();
const $ = id => document.getElementById(id);
const setText = (id,value) => {if ($(id).textContent !== String(value)) $(id).textContent = value;};
const cells = Array.from({length:64}, () => {const cell=document.createElement('div');cell.className='cell invalid';cell.textContent='—';$('map').appendChild(cell);return cell;});
const quality = {stale:'Chưa có dữ liệu mới',disconnected:'Mất kết nối',uncalibrated:'Cần lấy nền trống',calibrating:'Đang lấy nền…',good:'Đang theo dõi cụm',ambiguous:'Cụm nhập nhau: chưa rõ số lượng',fragmented:'Có thay đổi, cụm chưa ổn định',low_quality:'Thiếu dữ liệu, chưa thể đếm'};
const sensorMessages = {starting_sensor:'Đang khởi động cảm biến…',loading_sensor_firmware:'Đang khởi tạo VL53L8CX, chờ khoảng 15 giây…',waiting_for_first_frame:'Cảm biến đã khởi tạo, chờ khung đo đầu tiên…',sensor_not_found_check_SDA8_SCL9:'Chưa tìm thấy VL53L8CX. Kiểm tra nguồn, GND, SDA GPIO8 và SCL GPIO9.',sensor_not_found:'Chưa tìm thấy VL53L8CX. Kiểm tra nguồn và dây I²C.',init_failed:'Khởi tạo VL53L8CX thất bại. Kiểm tra nguồn và dây I²C.',ranging_start_failed:'Cảm biến chưa bắt đầu đo được. Kiểm tra nguồn và dây I²C.',no_fresh_frame_check_I2C:'Không nhận được khung đo mới. Kiểm tra dây I²C.',paused_for_IR_learning:'Tạm dừng dữ liệu cảm biến khi đang học / thiết lập remote. Dữ liệu sẽ tiếp tục khi hoàn tất.',sensor_task_memory_unavailable:'ESP32 chưa đủ RAM để khởi động tác vụ cảm biến.'};
async function api(path, data){const response=await fetch(new URL(path.replace(/^\//,''),apiBase),data===undefined?{cache:'no-store'}:{method:'POST',headers:{'Content-Type':'application/json',[mounted?'X-Chat-Token':'X-Local-Token']:token},body:JSON.stringify(data)});const result=await response.json();if(!response.ok)throw Error(result.error||result.message||'Lỗi máy chủ');return result;}
async function action(path,data){if(busy)return;busy=true;try{await api(path,data);await poll();}catch(error){$('notice').textContent=error.message;}finally{busy=false;}}
async function ports(){try{const list=await api('/api/ports'),old=$('port').value;$('port').replaceChildren();if(!list.length){const option=new Option('Chưa có cổng COM','');$('port').add(option);}for(const item of list)$('port').add(new Option(`${item.port} · ${item.description}`,item.port));if(list.some(x=>x.port===old))$('port').value=old;}catch(error){$('notice').textContent=error.message;}}
function render(state){
  lastState = state;
  const wifi = state.transport === 'wifi';
  const connected = state.connected ?? state.usb_connected;
  const e = state.edge, frame = e.frame;
  const goodFrame = connected && frame && !['stale', 'disconnected'].includes(e.quality);
  $('usb-controls').hidden = wifi;
  $('connection').textContent = connected ? (wifi ? 'Đã kết nối Wi-Fi' : `${state.port} · Đã mở USB`) :
    (wifi ? 'Chờ kết nối Wi-Fi' : 'Chưa kết nối');
  setText('count', goodFrame && e.in_view_count !== null ? e.in_view_count : '—');
  setText('quality', quality[e.quality] || e.quality);
  setText('fps', goodFrame ? e.fps : '—');
  setText('valid', goodFrame ? `${e.valid_zones}/64` : '—');
  setText('background', `${e.background_zones}/64`);
  setText('notice', state.error || (e.calibration_frames !== null ?
    `Đang lấy nền: ${e.calibration_frames}/45 khung. Giữ cảnh trống.` : e.message));
  $('calibrate').disabled = !$('empty').checked || !goodFrame || e.calibration_frames !== null;
  const probe = gate.update(connected ? e : null, performance.now());
  if (!state.error && state.sensor?.ready === false) $('notice').textContent = sensorMessages[state.sensor.message] || `Cảm biến chưa sẵn sàng: ${state.sensor.message}`;
  probe.halves.forEach((half,i)=>{const id=i===0?'a':'b';setText(`beam-${id}-state`,!half.known?'Chưa rõ':half.on?'Có tín hiệu':'Chưa có tín hiệu');setText(`beam-${id}-cells`,half.cells===null?'— ô thay đổi':`${half.cells} ô thay đổi`);const card=$(`beam-${id}-state`).parentElement;card.classList.toggle('active',half.known&&half.on);card.classList.toggle('unknown',!half.known);});
  setText('gate-status',probe.message);
  cells.forEach((cell,z)=>{const d=frame?.distance_mm[z],ok=goodFrame&&frame.nb_target_detected[z]>0&&[5,9].includes(frame.target_status[z])&&d>=20&&d<=4000;cell.className=`cell${ok?'':' invalid'}${probe.mask[z]?' gate-hit':''}`;cell.textContent=ok?d:'—';cell.style.backgroundColor=ok?`hsl(${Math.round(30+Math.min(d/3000,1)*170)} 48% 35%)`:'';const part=(gate.axis==='col'?z%8:Math.floor(z/8))<4?'A':'B';cell.title=`Vùng ${part}, ô ${z}: ${ok?d+' mm':'không có phép đo mới hợp lệ'}`;});
}
async function poll(){try{render(await api('/api/status'));}catch(error){$('connection').textContent='Mất máy chủ local';$('count').textContent='—';$('notice').textContent=error.message;$('calibrate').disabled=true;gate.reset();for(const id of ['a','b']){setText(`beam-${id}-state`,'Chưa rõ');setText(`beam-${id}-cells`,'— ô thay đổi');$(`beam-${id}-state`).parentElement.classList.remove('active');}setText('gate-status','Mất máy chủ; chưa rõ trạng thái A/B.');cells.forEach(c=>{c.className='cell invalid';c.style.backgroundColor='';c.textContent='—';});}}
$('connect').onclick=()=>action('/api/connect',{port:$('port').value});$('disconnect').onclick=()=>action('/api/disconnect',{});$('refresh').onclick=ports;$('calibrate').onclick=()=>action('/api/calibrate',{empty_confirmed:$('empty').checked});$('empty').onchange=()=>{if(lastState)render(lastState);};
$('gate-axis').onchange=()=>{gate.setAxis($('gate-axis').value);const byColumn=gate.axis==='col';setText('gate-parts',byColumn?'A: cột 0–3 · B: cột 4–7. Hướng vào/ra sẽ được xác định bằng phép thử.':'A: hàng 0–3 · B: hàng 4–7. Hướng vào/ra sẽ được xác định bằng phép thử.');$('gate-divider').className=`gate-divider axis-${gate.axis}`;if(lastState)render(lastState);};
(async()=>{try{token=(await api('/api/session')).token;await poll();if(lastState?.transport!=='wifi')await ports();const cycle=async()=>{await poll();setTimeout(cycle,200);};await cycle();}catch(error){$('notice').textContent=error.message;}})();
}

if (typeof window !== 'undefined' && window.parent !== window) {
  new ResizeObserver(() => window.parent.postMessage({type:'people-height',height:document.body.getBoundingClientRect().height},location.origin)).observe(document.body);
}
