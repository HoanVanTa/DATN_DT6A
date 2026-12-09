'use strict';

(() => {
  const element = id => document.getElementById(id);
  const sensorConnected = state => state?.connected ?? state?.usb_connected ?? false;
  const sr05MinBaselineMm = 500;
  const text = (id, value) => {
    const node = element(id);
    if (node.textContent !== String(value)) node.textContent = value;
  };
  const badge = (id, label, tone = '') => {
    text(id, label);
    element(id).className = `room-status ${tone}`;
  };
  document.querySelectorAll('[data-open-device]').forEach(button => {
    button.addEventListener('click', () => element('open-settings').click());
  });

  function renderAcSummary(data) {
    const state = data.state || {};
    const simulation = data.config?.mode === 'simulation';
    const demoReady = data.config?.demo && data.online;
    text('summary-ac-temp', Number.isFinite(state.temperature) ? state.temperature : '—');
    text('summary-profile', state.profile || (data.virtual_remote ? 'Chưa có hồ sơ' :
      simulation ? 'Thử điều khiển trên máy tính' : 'Chọn hồ sơ để điều khiển'));
    const status = demoReady ? 'Web sẵn sàng' : simulation ? 'Mô phỏng' : data.online ? 'Đã kết nối' : 'Mất kết nối';
    badge('summary-ac-badge', status, demoReady || !simulation && data.online ? 'good' : simulation ? 'warn' : 'error');
  }
  window.addEventListener('room-ac-status', event => renderAcSummary(event.detail));
  if (typeof current !== 'undefined' && current) renderAcSummary(current);

  let token = '';
  let sensorBase = '/api/people/';
  let busy = false;
  let lastState = null;
  let legacyTof = false;
  let sensorConfigKey = '';
  let diagramMode = 'live';
  let demoTimer;
  let flashTimer;
  let lastLiveEvent = '';
  let historyKey = '';
  let savedPassages = null;
  const historyScroll = element('doorway-history-scroll');
  const passageDate = new Intl.DateTimeFormat('vi-VN', {dateStyle: 'short', timeStyle: 'medium', timeZone: 'Asia/Ho_Chi_Minh'});
  let directionError = '';
  const directionKey = 'smart-room-doorway-direction-v1';
  let savedDirection;
  try {
    const saved = JSON.parse(localStorage.getItem(directionKey));
    if (['row', 'col'].includes(saved?.axis) && typeof saved.entry_low_to_high === 'boolean') savedDirection = saved;
  } catch {}
  function rememberDirection(config) {
    savedDirection = {axis: config.axis, entry_low_to_high: config.entry_low_to_high};
    try { localStorage.setItem(directionKey, JSON.stringify(savedDirection)); } catch {}
  }
  const describeDirection = config => `${config.entry_low_to_high ? 'A → B' : 'B → A'} · theo ${config.axis === 'row' ? 'hàng' : 'cột'}`;
  const roomIssues = {
    ambiguous_order: 'A và B đổi trạng thái quá sát nhau',
    merged: 'Nhiều cụm nhập nhau', lost_at_gate: 'Mất dấu ở ngưỡng cửa',
    gate_skipped: 'Thiếu điểm đo ở ngưỡng cửa', exit_at_zero: 'Thấy lượt ra khi bộ đếm bằng 0',
    signal_gap: 'Gián đoạn khung đo', low_quality: 'Thiếu ô đo hợp lệ',
    fragmented: 'Cụm bị vỡ liên tiếp', sensor_restart: 'Cảm biến khởi động lại',
    recalibrated: 'Đã lấy lại nền', config_changed: 'Đã đổi cách đếm', count_limit: 'Vượt giới hạn 200 người'
  };
  const figureColors = [['#79e3cc', '#337f88'], ['#a4b5ff', '#5865ac'], ['#ffce96', '#ba7d53'], ['#eeb3dd', '#995d99']];

  function svgNode(tag, attrs, content) {
    const node = document.createElementNS('http://www.w3.org/2000/svg', tag);
    Object.entries(attrs).forEach(([key, value]) => node.setAttribute(key, String(value)));
    if (content !== undefined) node.textContent = content;
    return node;
  }

  // An oblique camera projects world coordinates [across doorway, height, depth].
  const project = ([x, y, z]) => [380 + 54 * x + 33 * z, 258 - 12 * x + 24 * z - 59 * y];
  const points = vertices => vertices.map(v => project(v).map(n => n.toFixed(1)).join(',')).join(' ');
  const face = (vertices, fill, extra = {}) => svgNode('polygon', {points: points(vertices), fill, ...extra});
  const line3 = (a, b, stroke, width, extra = {}) => svgNode('polyline', {
    points: points([a, b]), fill: 'none', stroke, 'stroke-width': width, ...extra
  });
  const floor = (x0, z0, x1, z1, y = 0) => [[x0,y,z0], [x1,y,z0], [x1,y,z1], [x0,y,z1]];

  function block(x0, x1, z0, z1, y0, y1, [top, front, end]) {
    const node = svgNode('g', {});
    node.append(face([[x0,y0,z1], [x1,y0,z1], [x1,y1,z1], [x0,y1,z1]], front),
      face([[x0,y0,z0], [x0,y0,z1], [x0,y1,z1], [x0,y1,z0]], end), face(floor(x0,z0,x1,z1,y1), top));
    return node;
  }

  const scene = (() => {
    const svg = element('doorway-diagram');
    const scenery = svgNode('g', {'aria-hidden': 'true', 'data-scene': 'doorway-3d'});
    const trails = svgNode('g', {'aria-hidden': 'true'});
    const figures = svgNode('g', {});
    const labels = svgNode('g', {'aria-hidden': 'true'});
    const shade = svgNode('defs', {});
    for (const [id, stops] of [['deck-out', ['#243d55', '#172b40']], ['deck-in', ['#2d4f5b', '#203b49']],
      ['door-leaf', ['#4e6772', '#213747']], ['post-edge', ['#92aab0', '#54737e']]]) {
      const gradient = svgNode('linearGradient', {id, x1: 0, y1: 0, x2: .85, y2: 1});
      gradient.append(...stops.map((color, i) => svgNode('stop', {offset: i, 'stop-color': color})));
      shade.append(gradient);
    }
    const blur = svgNode('filter',{id:'deck-shadow',x:'-12%',y:'-20%',width:'124%',height:'150%'});
    blur.append(svgNode('feGaussianBlur',{stdDeviation:9}));
    shade.append(blur);
    scenery.append(face(floor(-4.73,-2.36,4.73,2.36,-.30),'#080e18',{filter:'url(#deck-shadow)',opacity:.68}),
      block(-4.72, 4.72, -2.37, 2.37, -.21, 0, ['#263d50','#172738','#112131']),
      face(floor(-4.72,-2.37,0,2.37), 'url(#deck-out)'), face(floor(0,-2.37,4.72,2.37), 'url(#deck-in)'));
    for (let x = -4; x <= 4; x++) scenery.append(line3([x,0,-2.37],[x,0,2.37],'#95bbcc',.7,{opacity:.16}));
    for (let z = -2; z <= 2; z++) scenery.append(line3([-4.72,0,z],[4.72,0,z],'#95bbcc',.7,{opacity:.14}));
    scenery.append(face(floor(-4.52,-1.1,4.52,1.1,.01), '#6db5bb', {opacity:.07}),
      line3([-4.52,.01,1.1],[4.52,.01,1.1],'#6cb4c2',1,{opacity:.32,'stroke-dasharray':'4 7'}),
      line3([-4.52,.01,-1.1],[4.52,.01,-1.1],'#6cb4c2',1,{opacity:.32,'stroke-dasharray':'4 7'}),
      line3([-4.7,0,2.37],[4.7,0,2.37],'#8ebdc6',1,{opacity:.65}),
      face(floor(-.22,-1.53,.22,1.53,.025),'#7ab0ba',{opacity:.50}),
      line3([0,.034,-1.45],[0,.034,1.45],'#a7f2e1',2,{opacity:.92}),
      block(-.17,.14,-2.38,-1.45,0,3.15,['#668391','#304e5f','#486678']));

    // Open leaf pivots away from the tracked corridor, leaving the aperture visible.
    const leaf = [[.17,.05,-1.4],[1.65,.05,-2.28],[1.65,2.87,-2.28],[.17,2.87,-1.4]];
    scenery.append(face(leaf,'url(#door-leaf)',{stroke:'#8ba5ad','stroke-width':1.2}),
      face([[.42,.84,-1.55],[1.41,.84,-2.14],[1.41,2.60,-2.14],[.42,2.60,-1.55]],'#294758',
        {stroke:'#698e9b','stroke-width':1}),
      line3([1.38,1.12,-2.12],[1.64,1.12,-2.26],'#e7c69c',3));
    const frame = ['#aac1c4','url(#post-edge)','#61838e'];
    scenery.append(block(-.25,.25,-1.53,-1.27,0,3.06,frame));
    const frameFront = svgNode('g', {'data-part': 'door-frame', 'aria-hidden': 'true'});
    frameFront.append(block(-.25,.25,1.27,1.53,0,3.06,frame), block(-.25,.25,-1.53,1.53,2.98,3.21,frame),
      line3([-.253,2.94,-1.22],[-.253,2.94,1.22],'#a6e8dc',2,{opacity:.65}));
    svg.replaceChildren(shade, scenery, trails, figures, frameFront, labels);

    const rigs = new Map();
    let orientation = '', raf = 0, previousTick = 0;
    const reduceMotion = matchMedia('(prefers-reduced-motion: reduce)');
    const goodPoint = p => Number.isFinite(p?.[0]) && Number.isFinite(p?.[1]);
    const clamp = n => Math.max(0, Math.min(7, n));

    function paintRig(rig) {
      const {id, x, z, phase, gait, direction, predicted, confirmed} = rig;
      const [light, shadow] = figureColors[(id - 1) % figureColors.length];
      const [px, py] = project([x, .016, z]);
      const step = Math.sin(phase) * gait * direction;
      const bounce = Math.abs(step) * .042;
      const node = rig.node;
      node.setAttribute('data-predicted', String(predicted));
      node.setAttribute('opacity', predicted ? '.46' : confirmed ? '1' : '.72');
      const parts = [svgNode('title', {}, `Cụm #${id}${predicted ? ' · vị trí dự đoán' : ''}`),
        svgNode('ellipse', {cx: px, cy: py, rx: 25, ry: 8, fill: '#071321', opacity: .66}),
        svgNode('ellipse', {cx: px, cy: py, rx: 21, ry: 7, fill: 'none', stroke: light,
          'stroke-width': 1.2, 'stroke-dasharray': predicted || !confirmed ? '4 3' : 'none', opacity:.74})];
      const leg = (offset, swing, color) => {
        const foot = [x + swing*.32, .10 + Math.max(0, -swing)*.19, z+offset];
        const knee = [x + swing*.18 + direction*.06, .60 + Math.max(0,-swing)*.10, z+offset];
        const hip = [x,1.08+bounce,z+offset];
        parts.push(svgNode('polyline',{points:points([hip,knee,foot]),fill:'none',stroke:color,'stroke-width':10,
          'stroke-linecap':'round','stroke-linejoin':'round'}), line3(foot,[foot[0]+direction*.14,foot[1],foot[2]],'#a0c0c9',6));
      };
      const arm = (offset, swing, color) => {
        parts.push(svgNode('polyline',{points:points([[x,1.67+bounce,z+offset],[x+swing*.13,1.43+bounce,z+offset*1.21],
          [x+swing*.27+direction*.04,1.22+bounce,z+offset*1.2]]),fill:'none',stroke:color,
          'stroke-width':8,'stroke-linecap':'round','stroke-linejoin':'round'}));
      };
      leg(-.105,step,'#344c65'); arm(-.26,-step,shadow); leg(.105,-step,'#54738a');
      const shoulder = 1.73+bounce, waist = 1.09+bounce;
      parts.push(face([[x-.09,shoulder,z-.23],[x+.11,shoulder,z-.23],[x+.12,shoulder,z+.23],[x-.09,shoulder,z+.23]],'#c2f3e7'),
        face([[x-.09,shoulder,z+.23],[x+.12,shoulder,z+.23],[x+.10,waist,z+.14],[x-.09,waist,z+.14]],shadow),
        face([[x-.09,shoulder,z-.23],[x-.09,shoulder,z+.23],[x-.09,waist,z+.14],[x-.09,waist,z-.14]],light));
      arm(.26,step,light);
      const [hx, hy] = project([x + direction*.035,1.99+bounce,z]);
      parts.push(svgNode('circle',{cx:hx,cy:hy,r:11,fill:light,stroke:shadow,'stroke-width':1.5}),
        svgNode('ellipse',{cx:hx-2.7,cy:hy-3.2,rx:4.5,ry:2.5,fill:'#ecfffc',opacity:.47}));
      const label = `#${id}`;
      const tagWidth = 15 + label.length * 7;
      parts.push(svgNode('rect',{x:hx-tagWidth/2,y:hy-41,width:tagWidth,height:21,rx:6,fill:'#101d2c',stroke:light,'stroke-width':1}),
        svgNode('text',{x:hx,y:hy-26,fill:'#e9f8fa','text-anchor':'middle',class:'scene-track-label'},label));
      node.replaceChildren(...parts);
    }

    function paint(now) {
      raf = 0;
      const dt = Math.min(64, previousTick ? now-previousTick : 16);
      previousTick = now;
      let moving = false;
      for (const rig of rigs.values()) {
        const dx = rig.target[0]-rig.x, dz = rig.target[1]-rig.z;
        const distance = Math.hypot(dx,dz);
        const follow = reduceMotion.matches || distance < .018 ? 1 : 1-Math.exp(-dt/68);
        rig.x += dx*follow;
        rig.z += dz*follow;
        rig.phase += Math.hypot(dx*follow,dz*follow)*4.6;
        const gait = !reduceMotion.matches && !rig.predicted && distance > .035 ? Math.min(1,distance*2) : 0;
        rig.gait += (gait-rig.gait)*(reduceMotion.matches ? 1 : Math.min(1,dt/75));
        moving ||= follow < 1 || Math.abs(rig.gait-gait) > .02;
        paintRig(rig);
      }
      if (moving && !document.hidden) raf = requestAnimationFrame(paint);
      else previousTick = 0;
    }

    function clear() {
      if (raf) cancelAnimationFrame(raf);
      raf = previousTick = 0;
      rigs.clear(); trails.replaceChildren(); figures.replaceChildren();
    }

    function render(config, tracks) {
      const rows = config.axis === 'row';
      const forward = config.entry_low_to_high !== false;
      const aligned = config.mode === 'doorway';
      const axisKey = `${rows}:${forward}:${aligned}`;
      if (orientation !== axisKey) {
        orientation = axisKey;
        clear();
        labels.replaceChildren(...[
          [-2.94,1.79,aligned ? `${forward ? 'A' : 'B'} · NGOÀI PHÒNG` : 'VÙNG A'],
          [2.93,1.79,aligned ? `${forward ? 'B' : 'A'} · TRONG PHÒNG` : 'VÙNG B']
        ].map(([x,z,label]) => {
          const [cx,cy] = project([x,0,z]);
          return svgNode('text',{x:cx,y:cy,'text-anchor':'middle',class:'scene-floor-label'},label);
        }));
      }
      const toWorld = ([r,c]) => [((clamp(rows ? r : c)/7)*7.9-3.95)*(!aligned || forward ? 1 : -1),
        (clamp(rows ? c : r)/7-.5)*1.84];
      const ids = new Set();
      const trailNodes = [];
      for (const track of tracks) {
        if (!Number.isInteger(track.id) || track.id < 1 || !goodPoint(track.center)) continue;
        ids.add(track.id);
        const trail = Array.isArray(track.trail) ? track.trail.filter(goodPoint).slice(-14) : [];
        const target = toWorld(!track.predicted && trail.length ? trail.at(-1) : track.center);
        let rig = rigs.get(track.id);
        if (!rig) {
          rig = {id:track.id,x:target[0],z:target[1],target,phase:0,gait:0,direction:1,
            node:svgNode('g',{'data-track-id':track.id,'data-part':'walking-figure'})};
          figures.append(rig.node);
          rigs.set(track.id,rig);
        }
        if (Math.abs(target[0]-rig.target[0]) > .025) rig.direction = Math.sign(target[0]-rig.target[0]);
        Object.assign(rig,{target,confirmed:Boolean(track.confirmed),predicted:Boolean(track.predicted)});
        const [color] = figureColors[(track.id-1)%figureColors.length];
        if (trail.length > 1) trailNodes.push(svgNode('polyline',{points:points(trail.map(p => {
          const [x,z] = toWorld(p); return [x,.045,z];
        })),fill:'none',stroke:color,'stroke-width':2.5,opacity:.6,'stroke-linecap':'round'}));
      }
      for (const [id, rig] of rigs) if (!ids.has(id)) {rig.node.remove(); rigs.delete(id);}
      trails.replaceChildren(...trailNodes);
      if (rigs.size && !raf) raf = requestAnimationFrame(paint);
      text('doorway-direction', aligned ? `Chiều vào: ${describeDirection({...config, entry_low_to_high: forward})}` :
        'Chưa căn chiều ngoài → trong.');
    }
    return {render,clear};
  })();

  function drawDoorway(config, tracks) { scene.render(config, tracks); }

  function drawHistory(events, saved = false) {
    const list = Array.isArray(events) ? saved ? events : events.slice(-5).reverse() : [];
    const key = JSON.stringify([diagramMode, saved, list]);
    if (key === historyKey) return;
    historyKey = key;
    const rows = list.map(event => {
      const row = document.createElement('tr');
      const label = {in: 'Vào', out: 'Ra', uncertain: 'Cần đối chiếu', discarded: 'Bỏ lượt thử',
        initialize: 'Số ban đầu', turn: 'Quay đầu'}[event.kind];
      const date = saved ? event.epoch > 0 ? new Date(event.epoch * 1000) : null :
        Number.isFinite(event.time) ? new Date(event.time * 1000) : null;
      const stamp = date ? saved ? passageDate.format(date) : date.toLocaleTimeString('vi-VN') :
        saved ? 'Chưa đồng bộ giờ' : '—';
      const detail = event.kind === 'discarded' ? `${roomIssues[event.reason] || 'Lượt chưa hoàn tất'} · Số thử: ${event.count}` :
        event.kind === 'uncertain' ? (roomIssues[event.reason] || 'Thiếu dữ liệu') : '';
      const icon = document.createElement('span');
      icon.className = 'event-mark';
      icon.dataset.kind = event.kind;
      icon.setAttribute('aria-hidden','true');
      icon.textContent = {in:'↘',out:'↗',turn:'↶',uncertain:'!',initialize:'·'}[event.kind] || '·';
      const action = row.insertCell();
      const body = document.createElement('div');
      body.className = 'doorway-history-kind';
      const title = document.createElement('strong');
      title.textContent = [event.track_id ? `#${event.track_id}` : '', label].filter(Boolean).join(' · ');
      body.append(icon, title);
      action.append(body);
      if (detail) {
        const note = document.createElement('small');
        note.textContent = detail;
        action.append(note);
      }
      row.insertCell().textContent = !detail && Number.isInteger(event.count) ? event.count : '—';
      const timestamp = row.insertCell();
      if (date) {
        const time = document.createElement('time');
        time.textContent = stamp;
        time.dateTime = date.toISOString();
        timestamp.append(time);
      } else {
        timestamp.textContent = stamp;
      }
      return row;
    });
    if (!rows.length) {
      const row = document.createElement('tr');
      const cell = row.insertCell();
      cell.colSpan = 3;
      cell.textContent = 'Chưa có lượt qua cửa.';
      rows.push(row);
    }
    const scrollTop = historyScroll.scrollTop;
    element('doorway-events').replaceChildren(...rows);
    historyScroll.scrollTop = scrollTop;
  }

  function renderSavedPassages(edge) {
    const history = savedPassages;
    const totals = element('doorway-history-totals');
    const data = history?.data;
    totals.hidden = !history;
    drawHistory(data?.events ?? edge?.events, Boolean(data));
    element('doorway-history-loading').hidden = history?.loading !== 'older';
    const retry = element('doorway-history-retry');
    retry.hidden = history?.error !== 'older' || history.loading === 'older';
    retry.disabled = !sensorConnected(lastState);
    if (!history) return;
    text('doorway-history-source', history.mode === 'hand' ? 'Thử tay' : data ? 'Đã lưu' : 'Trực tiếp');
    const warning = history.error === 'latest' ? ' · Chưa đọc được dữ liệu mới' :
      data?.write_failed ? ' · Một số lượt có thể chưa được lưu' : '';
    text('doorway-history-totals', data
      ? `Đã lưu ${data.entered} lượt vào · ${data.exited} lượt ra${warning}`
      : history.error ? 'Chưa đọc được lịch sử đã lưu trên ESP32.' : 'Đang tải lịch sử…');
  }

  async function loadSavedPassages(older = false) {
    const history = savedPassages;
    if (!history || history.loading || !sensorConnected(lastState)) return;
    const before = older ? history.data?.next_before : 0;
    if (older && !before) return;
    const request = older ? 'older' : 'latest';
    history.loading = request;
    history.checkedAt = Date.now();
    renderSavedPassages(lastState.edge);
    try {
      const response = await fetch(`/api/passage-history?mode=${history.mode}&before=${before}`, {cache: 'no-store'});
      const data = await response.json();
      if (!response.ok || !data.ready || !Array.isArray(data.events) || (before && data.next_before >= before)) {
        throw new Error('Lịch sử chưa sẵn sàng.');
      }
      if (savedPassages !== history) return;
      const previous = history.data;
      if (older) {
        data.events = previous.events.concat(data.events);
      } else if (previous) {
        if (historyScroll.scrollTop > 0) return;
        const overlap = previous.events.findIndex(event => event.id === data.next_before);
        if (overlap >= 0) {
          const total = data.entered + data.exited;
          data.events = data.events.concat(previous.events.slice(overlap + 1)).slice(0, total);
          data.next_before = data.events.length < total ? previous.next_before : 0;
        }
      }
      history.data = data;
      history.error = '';
    } catch {
      history.error = request;
    } finally {
      history.loading = '';
      if (savedPassages === history) {
        renderSavedPassages(lastState?.edge);
        loadOlderPassagesAtEnd();
      }
    }
  }

  function loadOlderPassagesAtEnd() {
    const remaining = historyScroll.scrollHeight - historyScroll.clientHeight - historyScroll.scrollTop;
    if (savedPassages?.data?.next_before && savedPassages.error !== 'older' && historyScroll.clientHeight && remaining <= 40) {
      void loadSavedPassages(true);
    }
  }

  function refreshSavedPassages(edge) {
    if (edge?.passage_history && lastState?.transport === 'wifi' && !lastState.simulated) {
      const mode = edge.hand_test ? 'hand' : 'doorway';
      const source = `${lastState.device_url}:${mode}`;
      if (source !== savedPassages?.source) {
        savedPassages = {source, mode, checkedAt: 0};
        historyScroll.scrollTop = 0;
      }
      const revision = `${edge.frame?.boot_id}:${edge.events?.at(-1)?.id}`;
      if (!element('people-view').hidden && historyScroll.scrollTop === 0 && !savedPassages.loading &&
          (revision !== savedPassages.revision || Date.now() - savedPassages.checkedAt >= 10000)) {
        savedPassages.revision = revision;
        void loadSavedPassages();
      }
    } else if (edge && sensorConnected(lastState) && savedPassages) {
      savedPassages = null;
      historyScroll.scrollTop = 0;
    }
    renderSavedPassages(edge);
    loadOlderPassagesAtEnd();
  }

  historyScroll.addEventListener('scroll', () => {
    if (historyScroll.scrollTop === 0 && savedPassages?.data) void loadSavedPassages();
    loadOlderPassagesAtEnd();
  });
  element('doorway-history-retry').addEventListener('click', () => {
    historyScroll.focus({preventScroll: true});
    void loadSavedPassages(true);
  });

  function clearFlash() {
    clearTimeout(flashTimer);
    element('doorway-event').hidden = true;
    delete element('doorway-stage').dataset.passage;
  }

  function flashPassage(event) {
    clearFlash();
    text('doorway-event', `#${event.track_id} ${event.kind === 'in' ? 'đã vào' : 'đã ra'}`);
    element('doorway-event').hidden = false;
    element('doorway-stage').dataset.passage = event.kind;
    flashTimer = setTimeout(clearFlash, 3300);
  }

  function renderDoorway(edge, measuring) {
    if (diagramMode !== 'live') return;
    drawDoorway(edge?.config || {}, measuring && ['good', 'ambiguous', 'fragmented'].includes(edge?.quality) ? edge.tracks || [] : []);
    savedPassages = null;
    renderSavedPassages(edge);
    if (!measuring) clearFlash();
    const latest = edge?.events?.at(-1);
    if (measuring && latest && ['in','out'].includes(latest.kind) && Number.isInteger(latest.track_id)) {
      const key = `${latest.time}:${latest.track_id}:${latest.kind}`;
      if (lastLiveEvent !== key && Date.now()/1000-latest.time < 5) flashPassage(latest);
      lastLiveEvent = key;
    }
    text('doorway-state', !measuring ? 'Chờ khung đo từ cảm biến.' :
      edge.quality === 'uncalibrated' ? 'Hãy lấy nền khi vùng nhìn trống để thấy dấu theo dõi.' :
      edge.quality === 'calibrating' ? 'Đang lấy nền trống.' :
      edge.config?.mode !== 'doorway' ? 'Xem vị trí cụm trên lưới 8×8. Căn chiều đi vào để bắt đầu ghi lượt.' :
      edge.room_issue ? `${roomIssues[edge.room_issue] || 'Chưa chắc số người'}. Đối chiếu và xác nhận lại số trong phòng.` :
      !edge.room_valid ? 'Chờ vùng cửa trống và xác nhận số người ban đầu.' :
      edge.doorway_pending ? 'Đang xác nhận cụm sang phía đối diện.' : 'Đang theo dõi lượt qua cửa.');
  }

  function chooseDiagram(mode) {
    if (diagramMode === mode) return;
    clearInterval(demoTimer);
    clearFlash();
    scene.clear();
    diagramMode = mode;
    element('doorway-live').setAttribute('aria-pressed', String(mode === 'live'));
    element('doorway-demo').setAttribute('aria-pressed', String(mode === 'demo'));
    element('doorway-demo-actions').hidden = mode !== 'demo';
    element('doorway-stage').dataset.mode = mode;
    text('doorway-source', mode === 'demo' ? 'CHẾ ĐỘ MÔ PHỎNG' : 'DỮ LIỆU THẬT');
    text('doorway-history-source', mode === 'demo' ? 'Mô phỏng' : 'Trực tiếp');
    if (mode === 'live') {
      renderDoorway(lastState?.edge, Boolean(sensorConnected(lastState) && lastState?.sensor?.ready !== false &&
        lastState?.edge?.frame && !['stale', 'disconnected'].includes(lastState.edge.quality)));
    } else {
      drawDoorway({mode: 'doorway'}, []);
      drawHistory([]);
      text('doorway-state', 'Mô phỏng minh họa. Chọn một tình huống; kết quả không đổi bộ đếm thật và không điều khiển điều hòa.');
    }
  }

  function playDoorDemo(kind) {
    clearInterval(demoTimer);
    clearFlash();
    scene.clear();
    const path = {in: [1, 1.7, 2.9, 3.7, 4.7, 5.7, 6.4],
      out: [6.4, 5.7, 4.7, 3.7, 2.6, 1.7, 1], turn: [1, 1.7, 2.9, 3.7, 2.9, 1.7, 1]}[kind];
    const baseline = kind === 'out' ? 1 : 0;
    let i = 0;
    drawHistory([]);
    const step = () => {
      const done = i === path.length - 1;
      const count = done ? (kind === 'in' ? 1 : 0) : baseline;
      drawDoorway({mode: 'doorway'}, [{id: 1, center: [3.7, path[i]], trail: path.slice(0, i + 1).map(col => [3.7, col]), confirmed: true}]);
      text('doorway-state', `Mô phỏng · trong phòng: ${count} · ${done ? ({in: 'đã vào', out: 'đã ra', turn: 'quay đầu, không tính lượt'})[kind] : 'đang di chuyển'}.`);
      if (done) {
        drawHistory([{kind, track_id: 1, count}]);
        if (kind !== 'turn') flashPassage({kind, track_id: 1});
        clearInterval(demoTimer);
      }
      i++;
    };
    step();
    demoTimer = setInterval(step, 260);
  }

  element('doorway-live').addEventListener('click', () => chooseDiagram('live'));
  element('doorway-demo').addEventListener('click', () => chooseDiagram('demo'));
  for (const button of document.querySelectorAll('[data-door-demo]')) {
    button.addEventListener('click', () => playDoorDemo(button.dataset.doorDemo));
  }
  function showSensorSection(id, target) {
    const panel = element(id);
    panel.open = true;
    (target || panel.querySelector('summary')).focus({preventScroll: true});
    (target?.closest('section') || panel).scrollIntoView({block: 'start'});
  }
  element('doorway-open-setup').addEventListener('click', () => {
    const edge = lastState?.edge;
    const form = element('tof-initialize-form');
    if (sensorConnected(lastState) && !form.hidden && (edge?.hand_test || edge?.baseline_optional || edge?.background_zones) &&
        (!edge.room_valid || !edge.hand_test && lastState.occupancy?.reason === 'conflict')) {
      element('door-count-settings').open = true;
      element('tof-initial-count').focus({preventScroll: true});
      form.scrollIntoView({block: 'start'});
      return;
    }
    if (sensorConnected(lastState) && edge?.frame && !edge.hand_test && !edge.baseline_optional && !edge.background_zones) {
      element('door-count-settings').open = true;
      element('tof-empty').focus({preventScroll: true});
      element('tof-baseline-step').scrollIntoView({block: 'nearest'});
      return;
    }
    const target = sensorConnected(lastState) && legacyTof && edge?.background_zones &&
      edge.config?.mode !== 'doorway' ? element('tof-learn-direction') : null;
    element('door-count-settings').open = true;
    showSensorSection('doorway-setup', target);
  });
  element('doorway-open-map').addEventListener('click', () => {
    element('door-count-settings').open = true;
    showSensorSection('doorway-detail');
  });
  element('tof-map-labels').addEventListener('change', event => {
    element('tof-map').classList.toggle('show-values', event.target.checked);
  });
  const probe = new GateProbe();
  const cells = Array.from({length: 64}, () => {
    const cell = document.createElement('div');
    cell.className = 'tof-cell invalid';
    cell.append(document.createElement('span'));
    cell.firstChild.textContent = '—';
    return cell;
  });
  element('tof-map').replaceChildren(...cells);
  const qualityLabels = {
    stale: 'Chờ khung đo mới', disconnected: 'Mất kết nối', uncalibrated: 'Cần lấy nền trống',
    calibrating: 'Đang lấy nền', good: 'Đang theo dõi', ambiguous: 'Các cụm đang nhập nhau',
    fragmented: 'Cụm chưa ổn định', low_quality: 'Thiếu phép đo hợp lệ'
  };
  const sensorMessages = {
    starting_sensor: 'Đang khởi động cảm biến.',
    loading_sensor_firmware: 'Đang khởi tạo VL53L8CX. Giữ dây nối ổn định và chờ khoảng 15 giây.',
    waiting_for_first_frame: 'Cảm biến đã khởi tạo, đang chờ khung đo đầu tiên.',
    sensor_not_found_check_SDA8_SCL9: 'Chưa tìm thấy VL53L8CX. Kiểm tra nguồn, GND chung, SDA ở GPIO8 và SCL ở GPIO9.',
    sensor_not_found: 'Chưa tìm thấy VL53L8CX. Kiểm tra nguồn và dây nối cảm biến.',
    init_failed: 'Chưa khởi tạo được cảm biến. Kiểm tra tiếp xúc dây và nguồn cấp.',
    ranging_start_failed: 'Cảm biến chưa bắt đầu đo được. Kiểm tra nguồn và dây I²C.',
    no_fresh_frame_check_I2C: 'Khung đo đã ngừng cập nhật. Kiểm tra nguồn và dây I²C của VL53L8CX.',
    check_sr05_echo: 'Có cảm biến HC-SR04 chưa trả khoảng cách hợp lệ. Kiểm tra nguồn, dây TRIG và mạch chia áp ECHO.',
    paused_for_IR_learning: 'Đang thiết lập / học remote. Dữ liệu cảm biến sẽ tiếp tục khi hoàn tất.',
    sensor_task_memory_unavailable: 'Bo chưa khởi động được phần đọc cảm biến. Cần kiểm tra bộ nhớ trên ESP32.',
    setup_save_failed: 'Chưa lưu được thiết lập bộ đếm vào bộ nhớ ESP32.'
  };

  async function sensorApi(path, data) {
    const options = {cache: 'no-store'};
    if (data !== undefined) Object.assign(options, {
      method: 'POST', headers: {'Content-Type': 'application/json', 'X-Chat-Token': token},
      body: JSON.stringify(data)
    });
    const response = await fetch(sensorBase + path, options);
    if (response.status === 401) window.location.replace('/login');
    // Keep a page reload usable while the previous server is being replaced.
    if (response.status === 404 && path === 'session' && sensorBase === '/api/people/') {
      sensorBase = '/people/api/';
      return sensorApi(path);
    }
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || result.message || 'Chưa kết nối được máy chủ.');
    return result;
  }

  function notice(message, warning = false) {
    text('tof-notice-text', message);
    element('tof-notice').className = `tof-notice${warning ? ' warn' : ''}`;
  }

  function updateControls() {
    const edge = lastState?.edge;
    const sr05 = !legacyTof;
    const fresh = edge?.frame && !['stale', 'disconnected'].includes(edge.quality);
    const calibrating = fresh && sensorConnected(lastState) && Number.isInteger(edge?.calibration_frames);
    const demo = lastState?.simulated === true;
    const mode = element('setup-mode-toggle');
    element('ab-threshold-setting').hidden = demo || lastState?.transport !== 'wifi' || typeof edge?.hand_test !== 'boolean' ||
      document.body.dataset.role === 'viewer';
    mode.disabled = busy || !token || !sensorConnected(lastState) || calibrating;
    const threshold = edge?.test_limit_mm / 10 || 10;
    const doorwayRange = doorwayRangeCm(edge);
    text('ab-threshold-current', edge?.hand_test ? `Thử tay dưới ${threshold} cm` :
      doorwayRange ? `Đếm qua cửa trong ${doorwayRange}` : 'Đang dùng nền cửa trống');
    text('setup-mode-toggle', edge?.hand_test ? 'Về chế độ đếm qua cửa' : `Thử tay dưới ${threshold} cm`);
    const upcoming = demo ? edge.next_passage : null;
    element('room-demo-actions').hidden = !demo;
    if (demo) {
      const count = edge.room_count;
      const enabled = Boolean(!busy && token && fresh && !calibrating && !upcoming && edge.gate_clear && edge.room_valid);
      for (const button of document.querySelectorAll('[data-room-demo]')) {
        const kind = button.dataset.roomDemo;
        button.disabled = !enabled || (kind === 'out' && count === 0) || (kind === 'in' && count === 200);
        button.classList.toggle('passage-active', edge.passage_highlight === kind);
      }
      element('room-demo-countdown').hidden = !upcoming || edge.doorway_pending;
      if (upcoming) {
        text('room-demo-countdown', `Lượt ${upcoming.kind === 'in' ? 'vào' : 'ra'} sau ${upcoming.seconds} giây`);
      }
      element('room-demo-link').disabled = busy || !token;
      text('room-demo-link', sensorConnected(lastState) ? 'Tạm ngắt dữ liệu' : 'Khôi phục dữ liệu');
    }
    element('tof-connect').disabled = busy || !token || !element('tof-port').value;
    element('tof-refresh').disabled = busy;
    element('tof-disconnect').disabled = busy || !token;
    element('tof-calibrate').disabled = busy || !token || edge?.hand_test === true || !sensorConnected(lastState) || !fresh ||
      lastState?.sensor?.ready === false || calibrating || (sr05 && edge?.valid_zones !== 2) ||
      (edge?.baseline_optional && (!edge.gate_clear || edge.doorway_pending)) ||
      (demo ? !edge?.gate_clear || Boolean(upcoming) : !element('tof-empty').checked);
    element('tof-calibrate').textContent = calibrating ?
      `Đang lấy nền · ${edge.calibration_frames}/${edge.calibration_target || 45}` :
      edge?.baseline_optional ? 'Ghi mốc cửa trống' : 'Lấy nền trống';
    element('tof-save-doorway').disabled = busy || !token;
    const clear = Boolean(!busy && token && fresh && sensorConnected(lastState) &&
      lastState.sensor?.ready !== false && edge.gate_clear && edge.background_zones);
    const trial = edge?.direction_trial;
    const active = ['waiting', 'tracking'].includes(trial?.state);
    element('tof-learn-direction').disabled = !clear || active;
    element('tof-learn-direction').textContent = edge?.config?.mode === 'doorway' || trial ? 'Đi thử lại' : 'Bắt đầu đi thử';
    element('tof-apply-direction').hidden = trial?.state !== 'ready';
    element('tof-apply-direction').disabled = !clear;
    element('tof-reuse-direction').hidden = !savedDirection || active || trial?.state === 'ready' || edge?.config?.mode === 'doorway';
    element('tof-reuse-direction').disabled = !clear;
    element('tof-initialize').disabled = busy || !token || !sensorConnected(lastState) || !fresh || edge?.quality !== 'good' ||
      edge?.config?.mode !== 'doorway' || edge.gate_clear !== true || (sr05 && edge.doorway_pending) ||
      Boolean(upcoming) || !element('tof-initial-confirm').checked;
    text('tof-direction-status', directionError || {
      waiting: 'Đang chờ. Đi từ ngoài vào trong trong vòng 30 giây.',
      tracking: 'Đã thấy chuyển động. Đi tiếp qua hẳn phía trong rồi để vùng quét trống.',
      ready: trial?.config ? `Đã đo được chiều vào ${describeDirection(trial.config)}.` : '',
      failed: trial?.message,
    }[trial?.state] || (!edge?.background_zones ? 'Cần lấy nền trống trước.' :
      edge.config?.mode === 'doorway' ? `Đang dùng chiều vào ${describeDirection(edge.config)}.` :
      edge.gate_clear ? 'Cửa đang trống, có thể bắt đầu đi thử.' : 'Chờ vùng quét trống để đi thử.'));
  }

  async function loadPorts() {
    const ports = await sensorApi('ports');
    const select = element('tof-port');
    const previous = select.value || lastState?.port;
    select.replaceChildren();
    for (const item of ports) select.add(new Option(`${item.port} · ${item.description}`, item.port));
    if (!ports.length) select.add(new Option('Chưa có cổng USB', ''));
    if (ports.some(item => item.port === previous)) select.value = previous;
    updateControls();
  }

  function doorwayRangeCm(edge) {
    const min = edge?.doorway_min_mm;
    const max = edge?.doorway_max_mm;
    return Number.isInteger(min) && Number.isInteger(max) && min > 0 && max >= min
      ? `${min / 10}–${max / 10} cm` : null;
  }

  function renderSr05(edge, fresh) {
    const handTest = edge?.hand_test === true;
    const threshold = edge?.test_limit_mm / 10 || 10;
    for (const letter of ['a', 'b']) {
      const mm = fresh && edge?.frame?.[letter + '_mm'];
      const blocked = mm && (handTest || edge.baseline_optional || edge.background_zones) && edge['blocked_' + letter];
      text(`sr05-${letter}-distance`, mm ? `${(mm / 10).toFixed(1).replace('.', ',')} cm` : '—');
      text(`sr05-${letter}-state`, !fresh ? 'Chờ số đo' : !mm ? 'Không có echo hợp lệ' :
        !handTest && !edge.baseline_optional && !edge.background_zones ? 'Chưa lấy nền' : edge.valid_zones !== 2 ? 'Chưa xác nhận vùng' :
        blocked ? (handTest ? 'Đã nhận tay' : 'Có vật cản') : 'Trống');
      element(`sr05-${letter}`).classList.toggle('active', Boolean(blocked));
    }
    refreshSavedPassages(edge);
    const doorwayRange = doorwayRangeCm(edge);
    const waitingForOtherZone = edge?.doorway_pending && edge.gate_clear && edge.doorway_follow_ms > 0;
    text('doorway-state', !fresh ? 'Chờ số đo từ hai cảm biến.' :
      edge.quality === 'calibrating' ? 'Đang lấy nền. Giữ cửa trống.' :
      edge.quality === 'low_quality' ? 'Cần số đo hợp lệ từ cả A và B.' :
      waitingForOtherZone ? `Đã nhận một mắt. Chờ mắt còn lại, tối đa ${edge.doorway_follow_ms / 1000} giây.` :
      handTest ? `Cả A và B chỉ nhận dưới ${threshold} cm.` :
      !edge.baseline_optional && !edge.background_zones ? 'Đang đo A/B.' :
      edge.doorway_pending ? 'Đang chờ xác nhận lượt qua cửa.' :
      !edge.room_valid ? 'Xác nhận số người hiện có khi cửa trống.' :
      doorwayRange ? `Đang đếm trong phạm vi ${doorwayRange} từ mỗi mắt.` : 'Đang đếm lượt qua cửa.');
  }

  function renderRadar(radar, simulated, roomCount) {
    if (simulated) {
      const presence = roomCount === null ? 'Chờ số người' : roomCount > 0 ? 'Có người' : 'Phòng trống';
      text('radar-room-status', `Radar · ${presence}`);
      text('radar-target-details', 'Nguồn trạng thái: số đếm A/B.');
      element('radar-target-details').hidden = false;
      return;
    }

    const target = {1: 'đang chuyển động', 2: 'vi chuyển động', 3: 'chuyển động và vi chuyển động'}[radar?.target];
    const presence = {occupied: target ? `Có người · ${target}` : 'Có người', clear: 'Chưa thấy người',
      settling: 'Đang xác nhận', stale: 'Mất dữ liệu', no_signal: 'Kiểm tra nguồn và dây TX → GPIO1'}[radar?.status] || 'Chờ tín hiệu';
    text('radar-room-status', `LD2410C · ${presence}`);
    const diagnostics = [['Chuyển động', radar?.moving], ['Vi chuyển động', radar?.stationary]]
      .filter(([, sample]) => sample)
      .map(([label, sample]) => `${label} ${sample.distance_cm} cm · năng lượng ${sample.energy}/100`)
      .join(' / ');
    text('radar-target-details', diagnostics);
    element('radar-target-details').hidden = !diagnostics;
  }

  function renderSensor(state) {
    const wifi = state.transport === 'wifi';
    const demo = state.simulated === true;
    const connected = sensorConnected(state);
    const endpoint = wifi ? state.device_url : state.port;
    const transport = wifi ? 'Wi-Fi' : 'USB';
    element('tof-wifi-settings').hidden = !wifi;
    element('tof-usb-controls').hidden = wifi || demo;
    element('doorway-open-setup').hidden = demo;
    text('tof-connection-hint', wifi ?
      (connected ? 'Đã nhận dữ liệu qua Wi-Fi.' : 'Kết nối ESP32 để nhận số đo qua Wi-Fi.') :
      'Chọn cổng USB của ESP32-S3 để thử cảm biến.');
    lastState = state;
    const edge = state.edge;
    const frame = edge.frame;
    const sensor = state.sensor || {};
    if (sensor.model === 'sr05' || frame?.type === 'sr05_frame') legacyTof = false;
    else if (frame?.type === 'tof_frame' || Array.isArray(frame?.distance_mm) ||
             /(?:tof|vl53)/i.test(sensor.firmware || '')) legacyTof = true;
    const sr05 = !legacyTof;
    const handTest = sr05 && edge.hand_test === true;
    const optionalBaseline = sr05 && edge.baseline_optional === true;
    for (const id of ['doorway-toggle', 'doorway-stage', 'doorway-key', 'doorway-detail',
      'tof-direction-step', 'tof-manual-direction']) element(id).hidden = sr05;
    element('sr05-zones').hidden = !sr05;
    if (sr05) {
      chooseDiagram('live');
      text('doorway-history-source', handTest ? 'Ngưỡng A/B' : 'Trực tiếp');
    }
    element('doorway-history-source').hidden = demo;
    text('doorway-title', sr05 ? 'Hai vùng cảm biến' : 'Cửa phòng 3D');
    text('summary-sensor-name', sr05 ? 'Cảm biến A/B' : 'VL53L8CX');
    element('tof-baseline-placement').hidden = sr05;
    element('tof-baseline-step').hidden = handTest;
    element('sr05-baseline-guide').hidden = !sr05 || demo || optionalBaseline;
    element('tof-count-confirm-hint').hidden = !optionalBaseline;
    text('tof-baseline-title', optionalBaseline ? 'Kiểm tra cửa trống (tùy chọn)' : 'Lấy nền cửa trống');
    element('tof-empty').closest('label').hidden = demo;
    text('tof-empty-label', sr05 ? 'Cả hai vùng A và B đang trống' : 'Vùng quét đang trống');
    const fresh = Boolean(connected && frame && !['stale', 'disconnected'].includes(edge.quality));
    const measuring = fresh && sensor.ready !== false;
    const roomValid = edge.room_valid && Number.isInteger(edge.room_count) &&
      (handTest ? connected : measuring && edge.quality === 'good');
    const waitingForEcho = sr05 && !handTest && measuring && edge.quality === 'low_quality' &&
      edge.room_valid && Number.isInteger(edge.room_count);
    const needsRecount = sr05 && connected && !edge.room_valid && edge.room_issue === 'signal_gap' &&
      Number.isInteger(edge.last_room_count);
    const roomDisplayCount = roomValid || waitingForEcho ? edge.room_count :
      needsRecount ? edge.last_room_count : '—';
    const conflict = !handTest && !demo && state.occupancy?.reason === 'conflict';
    element('tof-initialize-form').hidden = !sr05 && ((roomValid && !conflict) || edge.config?.mode !== 'doorway');
    text('tof-initialize', handTest ? 'Xác nhận số ban đầu' :
      sr05 ? 'Xác nhận số người' : conflict ? 'Xác nhận lại số người' : 'Xác nhận số ban đầu');
    text('tof-initial-confirm-label', handTest || demo ? 'Dùng số này để khởi tạo bộ đếm' : 'Tôi đã kiểm tra số người thực tế');
    text('tof-initial-label', handTest || demo ? 'Số người ban đầu' : 'Số người thực tế');
    text('tof-room-count', roomDisplayCount);
    text('doorway-total-in', Number.isInteger(roomDisplayCount) ? edge.entered : '—');
    text('doorway-total-out', Number.isInteger(roomDisplayCount) ? edge.exited : '—');
    const roomStatus = conflict ? 'Cần đối chiếu' : roomValid ? 'Đã khởi tạo' :
      waitingForEcho ? 'Chờ tín hiệu A/B' : needsRecount ? 'Cần xác nhận lại' : 'Chưa xác nhận';
    badge('tof-room-badge', roomStatus, roomValid && !conflict ? 'good' : 'warn');
    const handHint = roomValid ? (edge.room_issue ? 'Đã bỏ lượt chưa hoàn tất. Để cả hai mắt trống rồi thử lại.' :
      'A → B cộng 1 người. B → A trừ 1 người.') :
      'Để cả hai vùng trống rồi xác nhận số người ban đầu.';
    if (!roomValid && edge.room_issue && element('tof-room-message').textContent.startsWith('Đã xác nhận')) {
      text('tof-room-message', '');
    }
    text('tof-room-detail', !connected ? (demo ? 'Số người sẽ hiện lại khi khôi phục dữ liệu.' : 'Khi kết nối lại, đợi cửa trống rồi xác nhận số người.') :
      handTest ? handHint :
      waitingForEcho ? 'Đang chờ cả hai mắt đo lại để tiếp tục đếm.' :
      needsRecount ? 'Đang hiện số cuối trước khi gián đoạn. Xác nhận lại số người khi cửa trống.' :
      roomValid ? (sr05 ? 'Đang đếm từ lần xác nhận số người gần nhất.' :
      `${edge.entered} lượt vào · ${edge.exited} lượt ra từ lần xác nhận số ban đầu`) :
      !optionalBaseline && !edge.background_zones ? 'Lấy nền khi vùng cửa trống để bắt đầu.' :
      edge.config?.mode !== 'doorway' ? 'Căn chiều đi vào để bộ đếm phân biệt lượt vào và lượt ra.' :
      edge.room_issue ? `${roomIssues[edge.room_issue] || 'Chưa chắc số người'}. Cần xác nhận lại số người.` :
      'Đợi cửa trống rồi xác nhận số người đang ở trong phòng.');
    renderRadar(connected ? state.radar : null, demo, roomValid ? edge.room_count : null);
    text('occupancy-room-status', !sr05 || conflict ? state.occupancy?.message || '' : '');
    text('doorway-open-setup', handTest ? (roomValid ? 'Thiết lập bộ đếm' : 'Xác nhận số ban đầu ↘') :
      !measuring || roomValid ? 'Thiết lập bộ đếm' :
      !optionalBaseline && !edge.background_zones ? 'Lấy nền trống ↘' : edge.config?.mode !== 'doorway' ? 'Căn chiều đi vào ↘' : 'Xác nhận số người ↘');
    const configKey = JSON.stringify(edge.config);
    if (edge.config && configKey !== sensorConfigKey) {
      sensorConfigKey = configKey;
      element('tof-count-mode').value = edge.config.mode;
      element('tof-door-axis').value = edge.config.axis;
      element('tof-entry-direction').value = String(edge.config.entry_low_to_high);
      element('tof-axis').value = edge.config.axis;
      setVisualAxis(edge.config.axis);
    }
    const calibrating = measuring && Number.isInteger(edge.calibration_frames);
    const count = sr05 ? roomDisplayCount :
      fresh && Number.isInteger(edge.in_view_count) ? edge.in_view_count : '—';
    text('tof-count', count);
    text('summary-count', count);
    text('summary-count-label', !sr05 ? 'cụm trong vùng nhìn' : handTest ? 'số người mô phỏng' :
      needsRecount ? 'số người cuối · cần xác nhận' : waitingForEcho ? 'người · chờ tín hiệu' : 'người trong phòng');
    text('tof-quality', qualityLabels[edge.quality] || 'Chờ dữ liệu');
    badge('tof-quality-badge', edge.quality === 'good' ? 'Đang đo' : calibrating ? 'Lấy nền' : fresh ? 'Cần kiểm tra' : 'Chờ dữ liệu', edge.quality === 'good' ? 'good' : 'warn');
    badge('tof-connection', demo ? (connected ? 'Đang nhận dữ liệu' : 'Đã tạm ngắt') :
      (connected ? `Đã kết nối ${transport}` : `Chờ kết nối ${transport}`), connected ? 'good' : 'warn');
    badge('summary-sensor-badge', measuring ? (!handTest && !optionalBaseline && !edge.background_zones && !calibrating ? 'Cần lấy nền' : 'Đang đo') : connected ? 'Chờ cảm biến' :
      'Chưa kết nối', measuring ? 'good' : 'warn');
    text('summary-sensor', measuring ? calibrating ? 'Đang lấy nền' : 'Đã nhận dữ liệu' : connected ? 'Cần kiểm tra' : 'Chờ cảm biến');
    text('summary-sensor-detail', measuring ? (sr05 ? `${edge.valid_zones}/2 cảm biến có số đo hợp lệ` :
      `${edge.valid_zones}/64 ô hợp lệ · ${edge.fps} khung/giây`) :
      connected ? 'Kiểm tra nguồn và dây nối cảm biến' : `Xem kết nối ${transport} trong mục Đếm người`);
    text('tof-fps', fresh ? edge.fps : '—');
    text('tof-valid', fresh ? `${edge.valid_zones}/64` : '—');
    text('tof-background', `${edge.background_zones}/64`);
    element('tof-background-bar').value = edge.background_zones;
    element('tof-disconnect').hidden = !state.port;
    element('tof-connect').textContent = state.usb_connected ? 'Kết nối lại' : 'Kết nối';
    let message = state.error || edge.message;
    if (!endpoint) message = state.error || (wifi ? 'Chọn ESP32-S3 thật trong Thiết lập kết nối.' : 'Chọn cổng USB để bắt đầu.');
    else if (state.error) message = state.error;
    else if (sensor.ready === false) message = sensorMessages[sensor.message] || `Cảm biến chưa sẵn sàng · ${sensor.message}`;
    else if (sr05 && !wifi) message = 'Để thiết lập bộ đếm HC-SR04, kết nối ESP32-S3 qua Wi-Fi. Có thể đọc thử A/B qua Serial Monitor.';
    else if (waitingForEcho) message = 'Đang chờ tín hiệu từ cả hai cảm biến.';
    else if (['check_sr05_echo', 'setup_save_failed'].includes(sensor.message)) message = sensorMessages[sensor.message];
    else if (frame && !fresh) message = 'Chưa có khung đo mới. Kiểm tra nguồn và kết nối của ESP32-S3.';
    else if (!fresh) message = 'Đang chờ cảm biến khởi động.';
    else if (calibrating) message = `Đang lấy nền ${edge.calibration_frames}/${edge.calibration_target || 45} khung. Giữ cửa trống.`;
    else if (measuring && edge.quality === 'uncalibrated' && !edge.message) {
      message = sr05 ? 'Đã nhận số đo từ A và B.' :
        'Đã nhận dữ liệu cảm biến. Để trống vùng nhìn, đánh dấu xác nhận rồi bấm Lấy nền trống.';
    }
    else if (measuring && edge.quality === 'good' && edge.config?.mode !== 'doorway') message = 'Đã có nền. Căn chiều đi vào để bắt đầu đếm lượt.';
    if (demo) {
      if (!connected) message = 'Luồng cảm biến đang tạm ngắt. Bấm Khôi phục dữ liệu để tiếp tục.';
      else if (calibrating) message = 'Đang lấy nền cửa trống.';
      else if (edge.doorway_pending) {
        message = {in: 'Đang nhận diện một người vào.', out: 'Đang nhận diện một người ra.',
          turn: 'Đang nhận diện một lượt quay đầu.'}[edge.passage_highlight];
      } else if (edge.next_passage?.kind === 'in') message = `Đã lấy nền. Số người ban đầu là ${edge.room_count}.`;
      else if (edge.next_passage?.kind === 'out') message = 'Đã ghi lượt vào. Lượt ra sẽ tự chạy sau 60 giây.';
      else if (edge.passage_highlight === 'out') message = `Đã ghi lượt ra. Trong phòng còn ${edge.room_count} người.`;
      else message = 'Nhập số người ban đầu rồi bấm Lấy nền trống để chạy kịch bản.';
      notice(message, !connected);
    } else {
      notice(message || (sr05 ? 'A → B: vào phòng. B → A: ra khỏi phòng.' : 'Chờ dữ liệu cảm biến.'),
        Boolean(endpoint && ((!measuring && !calibrating) || sensor.message === 'check_sr05_echo')));
    }
    const nearZones = sr05 && measuring && !calibrating && (optionalBaseline || !edge.background_zones || element('tof-empty').checked)
      ? ['A', 'B'].filter(zone => {
        const letter = zone.toLowerCase();
        const mm = frame[letter + '_mm'];
        const baseline = edge[`background_${letter}_mm`];
        return mm > 0 && (mm < sr05MinBaselineMm || (optionalBaseline && baseline && mm + 100 < baseline));
      }) : [];
    element('tof-baseline-hint').classList.toggle('warn', nearZones.length > 0);
    text('tof-baseline-hint', !connected ? (demo ? 'Chờ khôi phục dữ liệu.' : 'Chờ kết nối ESP32.') :
      calibrating ? 'Giữ cửa trống trong lúc lấy nền.' :
      demo ? 'Lấy nền sẽ khởi tạo bộ đếm và chạy một lượt vào, một lượt ra.' :
      nearZones.length ? optionalBaseline ? `Có vật ở gần vùng ${nearZones.join(' và ')}. Kiểm tra cửa trước khi ghi mốc.` :
        `${nearZones.join(' và ')} đang đo dưới 50 cm. Kiểm tra lại khi cửa trống.` :
      optionalBaseline && fresh ? edge.background_zones ? 'Đã lưu mốc để đối chiếu vật cản ở cửa.' :
        'Ghi mốc để đối chiếu khi nghi có vật cản ở cửa.' :
      edge.background_zones >= (sr05 ? 2 : 40) ? 'Đã có nền. Lấy lại khi dời cảm biến.' :
      fresh ? 'Để trống lối đi rồi tích xác nhận.' : 'Đang chờ số đo mới.');
    if (sr05) {
      text('doorway-direction', handTest ? 'A → B: +1 · B → A: −1' : 'A → B: vào · B → A: ra');
      renderSr05(edge, fresh);
      updateControls();
      window.dispatchEvent(new CustomEvent('room-people-status', {detail: state}));
      return;
    }
    const gate = probe.update(connected ? edge : null, performance.now());
    renderDoorway(edge, measuring);
    text('tof-gate-status', gate.message);
    gate.halves.forEach((half, index) => {
      const letter = index === 0 ? 'a' : 'b';
      text(`tof-beam-${letter}-state`, !half.known ? 'Chưa rõ' : half.on ? 'Có tín hiệu' : 'Vùng đang trống');
      text(`tof-beam-${letter}-cells`, half.cells === null ? '— ô thay đổi' : `${half.cells} ô thay đổi`);
      element(`tof-beam-${letter}`).classList.toggle('active', half.known && half.on);
    });
    cells.forEach((cell, index) => {
      const distance = frame?.distance_mm[index];
      const valid = fresh && frame.nb_target_detected[index] > 0 && [5, 9].includes(frame.target_status[index]) && distance >= 20 && distance <= 4000;
      cell.className = `tof-cell${valid ? '' : ' invalid'}${valid && (edge.foreground_mask?.[index] || gate.mask[index]) ? ' hit' : ''}`;
      cell.firstChild.textContent = valid ? distance : '—';
      const depth = Math.max(0,Math.min((distance-100)/2200,1));
      cell.style.backgroundColor = valid ? `hsl(${174+43*depth} ${53-11*depth}% ${64-42*depth}%)` : '';
      cell.style.color = valid && depth < .48 ? '#142836' : '';
      cell.title = `Ô ${index} · ${valid ? `${distance} mm` : 'chưa có phép đo hợp lệ'}`;
    });
    const diagnostics = [endpoint || transport, `${state.received_frames} khung đã nhận`];
    if (edge.source === 'esp32') diagnostics.push('Đếm trên ESP32-S3');
    if (sensor.alive === 1) diagnostics.push('Chip đã được nhận diện');
    else if (sensor.alive === 0) diagnostics.push('Chưa nhận diện được chip');
    if (sensor.firmware) diagnostics.push(sensor.firmware);
    if (sensor.driver_error) diagnostics.push(`Mã lỗi driver ${sensor.driver_error}`);
    text('tof-diagnostics', diagnostics.join(' · '));
    updateControls();
    window.dispatchEvent(new CustomEvent('room-people-status', {detail: state}));
  }

  function renderUnavailable(message) {
    lastState = null;
    element('tof-initialize-form').hidden = legacyTof;
    text('doorway-open-setup', 'Thiết lập bộ đếm');
    window.dispatchEvent(new CustomEvent('room-people-status', {detail: null}));
    probe.reset();
    notice(message, true);
    badge('summary-sensor-badge', 'Chưa sẵn sàng', 'warn');
    badge('tof-connection', 'Chưa có kết nối', 'warn');
    element('tof-baseline-hint').classList.remove('warn');
    text('tof-baseline-hint', 'Chờ kết nối ESP32.');
    badge('tof-quality-badge', 'Chờ dữ liệu', 'warn');
    text('summary-sensor', 'Chờ kết nối');
    text('summary-sensor-detail', 'Kiểm tra kết nối cảm biến');
    for (const id of ['summary-count', 'tof-count', 'tof-room-count', 'doorway-total-in', 'doorway-total-out', 'tof-fps', 'tof-valid', 'tof-background']) text(id, '—');
    badge('tof-room-badge', 'Chưa xác nhận', 'warn');
    text('tof-room-detail', 'Chưa có dữ liệu mới để xác nhận số người.');
    text('radar-room-status', 'LD2410C · Chờ tín hiệu');
    text('radar-target-details', '');
    element('radar-target-details').hidden = true;
    text('occupancy-room-status', '');
    text('tof-quality', 'Chờ máy chủ và dữ liệu mới');
    text('tof-gate-status', 'Chờ kết nối và khung đo mới.');
    if (element('sr05-zones').hidden) renderDoorway(null, false);
    else renderSr05(null, false);
    element('tof-background-bar').value = 0;
    for (const letter of ['a', 'b']) {
      text(`tof-beam-${letter}-state`, 'Chưa rõ');
      text(`tof-beam-${letter}-cells`, '— ô thay đổi');
      element(`tof-beam-${letter}`).classList.remove('active');
    }
    cells.forEach(cell => { cell.className = 'tof-cell invalid'; cell.firstChild.textContent = '—'; cell.style.backgroundColor = ''; cell.style.color = ''; });
    updateControls();
  }

  async function poll() {
    try { renderSensor(await sensorApi('status')); }
    catch (error) { renderUnavailable(error.message); }
  }

  async function action(path, data) {
    if (busy || !token) return false;
    busy = true;
    updateControls();
    try {
      if (path === 'connect' && lastState?.usb_connected) await sensorApi('disconnect', {});
      const result = await sensorApi(path, data);
      await poll();
      return result;
    } catch (error) {
      if (path === 'direction') directionError = error.message;
      if (path === 'initialize') text('tof-room-message', error.message);
      if (path === 'hand-test') {
        text('setup-mode-message', error.message);
        element('setup-mode-message').hidden = false;
      }
      notice(error.message, true);
      return false;
    }
    finally { busy = false; updateControls(); }
  }
  element('setup-mode-toggle').addEventListener('click', async () => {
    element('setup-mode-message').hidden = true;
    if (await action('hand-test', {enabled: !lastState?.edge?.hand_test})) {
      element('tof-initial-confirm').checked = false;
      text('tof-room-message', '');
      updateControls();
    }
  });
  for (const button of document.querySelectorAll('[data-room-demo]')) {
    button.addEventListener('click', () => action('demo', {action: button.dataset.roomDemo}));
  }
  element('room-demo-link').addEventListener('click', () => {
    action('demo', {action: sensorConnected(lastState) ? 'pause' : 'resume'});
  });
  element('tof-connect').addEventListener('click', () => action('connect', {port: element('tof-port').value}));
  element('tof-disconnect').addEventListener('click', () => action('disconnect', {}));
  element('tof-calibrate').addEventListener('click', async () => {
    directionError = '';
    chooseDiagram('live');
    if (lastState?.simulated) {
      const input = element('tof-initial-count');
      if (!input.reportValidity()) return;
      if (input.valueAsNumber > 199) {
        text('tof-room-message', 'Nhập số người ban đầu từ 0 đến 199 để chạy kịch bản.');
        return;
      }
      if (await action('calibrate', {initial_count: input.valueAsNumber})) text('tof-room-message', '');
      return;
    }
    if (await action('calibrate', {empty_confirmed: element('tof-empty').checked, doorway_setup: true})) {
      element('tof-empty').checked = false;
      text('tof-room-message', '');
      updateControls();
    }
  });
  element('tof-learn-direction').addEventListener('click', () => {
    directionError = '';
    chooseDiagram('live');
    action('direction', {action: 'start'});
  });
  element('tof-apply-direction').addEventListener('click', async () => {
    directionError = '';
    const result = await action('direction', {action: 'apply'});
    if (result) {
      rememberDirection(result.direction);
      element('tof-initial-count').focus();
    }
  });
  element('tof-reuse-direction').addEventListener('click', async () => {
    directionError = '';
    if (await action('configure', {mode: 'doorway', ...savedDirection})) element('tof-initial-count').focus();
  });
  element('tof-empty').addEventListener('change', updateControls);
  element('tof-port').addEventListener('change', updateControls);
  element('tof-refresh').addEventListener('click', async () => {
    try { await loadPorts(); } catch (error) { notice(error.message, true); }
  });
  function setVisualAxis(axis) {
    probe.setAxis(axis);
    const columns = probe.axis === 'col';
    element('tof-divider').className = `tof-divider ${columns ? 'columns' : 'rows'}`;
    text('tof-parts', columns ? 'A là cột 0–3, B là cột 4–7.' : 'A là hàng 0–3, B là hàng 4–7.');
  }
  element('tof-axis').addEventListener('change', () => {
    setVisualAxis(element('tof-axis').value);
    if (lastState) renderSensor(lastState);
  });
  element('tof-initial-confirm').addEventListener('change', updateControls);
  element('tof-doorway-form').addEventListener('submit', async event => {
    event.preventDefault();
    const ok = await action('configure', {mode: element('tof-count-mode').value, axis: element('tof-door-axis').value,
      entry_low_to_high: element('tof-entry-direction').value === 'true'});
    if (ok) {
      if (lastState?.edge.config?.mode === 'doorway') rememberDirection(lastState.edge.config);
      text('tof-room-message', 'Đã áp dụng cách đếm. Khi vùng cửa trống, xác nhận số người ban đầu.');
      updateControls();
    }
  });
  element('tof-initialize-form').addEventListener('submit', async event => {
    event.preventDefault();
    const ok = await action('initialize', {number: Number(element('tof-initial-count').value), confirmed: element('tof-initial-confirm').checked});
    if (ok) {
      element('tof-initial-confirm').checked = false;
      text('tof-room-message', lastState?.edge?.hand_test ? '' : lastState?.simulated ? 'Đã đặt số người ban đầu.' :
        'Đã xác nhận. Bộ đếm sẽ tự cập nhật sau mỗi lượt vào hoặc ra.');
      updateControls();
    }
  });

  (async () => {
    try {
      token = (await sensorApi('session')).token;
      await poll();
      if (lastState && lastState.transport !== 'wifi' && !lastState.simulated) await loadPorts();
      const cycle = async () => {
        await poll();
        const panel = element('people-view').getBoundingClientRect();
        const visible = !document.hidden && panel.bottom > 0 && panel.top < window.innerHeight;
        setTimeout(cycle, visible ? 200 : 750);
      };
      await cycle();
    } catch (error) { renderUnavailable(error.message); }
  })();
})();
