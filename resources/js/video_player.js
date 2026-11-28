(function () {
  // Smart Video Player (Windows). Виконується в усіх кадрах; параметри підставляє C++ (див. core/video.cpp).
  if (window.__dmuVideo) return;
  var st = {auto: __AUTO__, rate: __RATE__, gestures: __GESTURES__, brightness: 1,
            subs: {auto: __SUBAUTO__, lang: '__SUBLANG__', size: __SUBSIZE__, color: '__SUBCOLOR__', bg: __SUBBG__}};

  function vids() { return Array.prototype.slice.call(document.querySelectorAll('video')); }
  function area(v) { var r = v.getBoundingClientRect(); return r.width * r.height; }
  function fsElement() { return document.fullscreenElement || document.webkitFullscreenElement || null; }

  // Головне відео: у повноекранному режимі — воно; інакше найбільше відтворюване; інакше найбільше.
  function pick() {
    var fs = fsElement();
    if (fs) {
      var inner = fs.tagName === 'VIDEO' ? fs : (fs.querySelector ? fs.querySelector('video') : null);
      if (inner) return inner;
    }
    var all = vids().filter(function (v) { return v.readyState > 0; });
    var playing = all.filter(function (v) { return !v.paused && !v.ended; });
    var pool = playing.length ? playing : all;
    pool.sort(function (a, b) { return area(b) - area(a); });
    return pool[0] || null;
  }

  // Відео у вкладених iframe: команда кадрам передається через postMessage (скрипт у них теж працює).
  function forward(msg) {
    for (var i = 0; i < window.frames.length; i++) {
      try { window.frames[i].postMessage(msg, '*'); } catch (_) {}
    }
  }

  function applyRate() {
    vids().forEach(function (v) { try { v.playbackRate = st.rate; } catch (_) {} });
  }

  function applyBrightness(v) {
    if (!v) return;
    v.style.filter = st.brightness === 1 ? '' : 'brightness(' + st.brightness + ')';
  }

  function configure(auto, rate, gestures) {
    st.auto = !!auto;
    st.rate = rate > 0 ? rate : 1;
    st.gestures = !!gestures;
    applyRate();
    forward({__dmuVideo: 'cfg', auto: st.auto, rate: st.rate, gestures: st.gestures});
  }

  // Субтитри: вигляд реплік (::cue) і автоматичний вибір вбудованої доріжки за мовою.
  function applySubStyle() {
    var host = document.head || document.documentElement;
    if (!host) return;
    var el = document.getElementById('dmu-sub-style');
    if (!el) { el = document.createElement('style'); el.id = 'dmu-sub-style'; host.appendChild(el); }
    el.textContent = 'video::cue{color:' + st.subs.color + ';background-color:rgba(0,0,0,' + (st.subs.bg / 100) +
      ');font-size:' + st.subs.size + '%}';
  }

  function textTracksOf(v) {
    var out = [];
    for (var i = 0; i < v.textTracks.length; i++) {
      var t = v.textTracks[i];
      if (t.kind === 'subtitles' || t.kind === 'captions') out.push(t);
    }
    return out;
  }

  // Перша доріжка потрібної мови (потім англійська) вмикається, якщо користувач ще нічого не обрав.
  function autoSubs(v) {
    if (!st.subs.auto || !v.textTracks) return;
    var tracks = textTracksOf(v);
    if (!tracks.length || tracks.some(function (t) { return t.mode === 'showing'; })) return;
    function find(lang) {
      return tracks.filter(function (t) { return (t.language || '').toLowerCase().indexOf(lang) === 0; })[0];
    }
    var best = find(st.subs.lang) || find('en');
    if (best) best.mode = 'showing';
  }

  // Додає доріжку з готового WebVTT (завантажено з файлу). Повертає: 'ok' | 'none' | 'error'.
  function addSubtitles(vtt, label, lang) {
    var v = pick();
    if (!v) return 'none';
    try {
      var url = URL.createObjectURL(new Blob([vtt], {type: 'text/vtt'}));
      var t = document.createElement('track');
      t.kind = 'subtitles'; t.label = label || 'Субтитри'; t.srclang = lang || 'und'; t.src = url; t.default = true;
      textTracksOf(v).forEach(function (x) { x.mode = 'disabled'; });
      v.appendChild(t);
      t.track.mode = 'showing';
      applySubStyle();
      return 'ok';
    } catch (_) { return 'error'; }
  }

  // Стан головного відео для історії переглядів: '{"t":секунди,"d":тривалість}' або '' (немає відео / пряма трансляція).
  function snapshot() {
    var v = pick();
    if (!v || !isFinite(v.duration) || v.duration <= 0) return '';
    return JSON.stringify({t: v.currentTime, d: v.duration, p: v.paused});
  }

  // Продовжити з позиції t, якщо глядач ще не перемотував: чекає на метадані, не заважає, коли вже йде перегляд.
  var resumed = false;
  function resume(t) {
    var v = pick();
    t = +t;
    if (!v || !isFinite(t) || t <= 0 || resumed) return 'none';
    function go() {
      if (resumed || v.currentTime > 2) return;       // глядач уже перемотав/дивиться далі
      if (isFinite(v.duration) && t >= v.duration - 1) return;
      resumed = true;
      try { v.currentTime = t; } catch (_) {}
    }
    if (v.readyState >= 1) go(); else v.addEventListener('loadedmetadata', go, {once: true});
    return 'ok';
  }

  function configureSubs(auto, lang, size, color, bg) {
    st.subs = {auto: !!auto, lang: String(lang), size: +size, color: String(color), bg: +bg};
    applySubStyle();
    vids().forEach(autoSubs);
    forward({__dmuVideo: 'subcfg', a: st.subs.auto, l: st.subs.lang, s: st.subs.size, c: st.subs.color, b: st.subs.bg});
  }

  // Відео поверх інших вікон (Picture-in-Picture). Повертає: 'ok' | 'closed' | 'unsupported' | 'none'.
  function pip() {
    if (!document.pictureInPictureEnabled) return 'unsupported';
    if (document.pictureInPictureElement) {
      try { document.exitPictureInPicture(); } catch (_) {}
      return 'closed';
    }
    var v = pick();
    if (!v || v.disablePictureInPicture || !v.requestPictureInPicture) return 'none';
    try { v.requestPictureInPicture().catch(function () {}); } catch (_) { return 'unsupported'; }
    return 'ok';
  }

  Object.defineProperty(window, '__dmuVideo', {
    value: {configure: configure, configureSubs: configureSubs, addSubtitles: addSubtitles, snapshot: snapshot, resume: resume, pip: pip, state: st},
    enumerable: false, configurable: false, writable: false
  });

  window.addEventListener('message', function (e) {
    var d = e.data;
    if (!d || d.__dmuVideo === undefined || e.source !== window.parent) return;
    if (d.__dmuVideo === 'cfg') configure(d.auto, d.rate, d.gestures);
    if (d.__dmuVideo === 'subcfg') configureSubs(d.a, d.l, d.s, d.c, d.b);
  });

  // Швидкість: застосовуємо при готовності та початку відтворення (сайти часто скидають її самі).
  function onMedia(e) {
    var v = e.target;
    if (!(v instanceof HTMLVideoElement)) return;
    if (st.rate !== 1 && v.playbackRate !== st.rate) { try { v.playbackRate = st.rate; } catch (_) {} }
    if (e.type === 'loadedmetadata') { autoSubs(v); applySubStyle(); }
  }
  document.addEventListener('loadedmetadata', onMedia, true);
  document.addEventListener('playing', onMedia, true);

  // Автоматичний повноекранний режим: лише після жесту користувача, для великих відео без циклу.
  document.addEventListener('play', function (e) {
    var v = e.target;
    if (!(v instanceof HTMLVideoElement) || !st.auto || fsElement()) return;
    if (!navigator.userActivation || !navigator.userActivation.isActive) return;
    var r = v.getBoundingClientRect();
    if (v.loop || r.width < 240 || r.height < 135) return;
    try {
      var p = (v.requestFullscreen || v.webkitRequestFullscreen).call(v);
      if (p && p.catch) p.catch(function () {});
    } catch (_) {}
  }, true);

  // Жести колесом у повноекранному режимі: колесо — гучність, Shift — перемотування ±5 с, Ctrl — яскравість.
  window.addEventListener('wheel', function (e) {
    if (!st.gestures || !fsElement()) return;
    var v = pick();
    if (!v) return;
    var up = e.deltaY < 0;
    if (e.shiftKey) {
      var end = isFinite(v.duration) ? v.duration : Number.MAX_VALUE;
      try { v.currentTime = Math.max(0, Math.min(end, v.currentTime + (up ? 5 : -5))); } catch (_) {}
    } else if (e.ctrlKey) {
      st.brightness = Math.max(0.3, Math.min(1.7, Math.round((st.brightness + (up ? 0.1 : -0.1)) * 10) / 10));
      applyBrightness(v);
    } else {
      try { v.volume = Math.max(0, Math.min(1, Math.round((v.volume + (up ? 0.05 : -0.05)) * 100) / 100)); v.muted = false; } catch (_) {}
    }
    e.preventDefault();
  }, {passive: false, capture: true});

  // Вихід із повного екрана повертає яскравість.
  document.addEventListener('fullscreenchange', function () {
    if (fsElement()) return;
    st.brightness = 1;
    vids().forEach(applyBrightness);
  });
})();
