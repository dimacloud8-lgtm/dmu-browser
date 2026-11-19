(function () {
  if (window.__dmuVideo) return;
  var st = {auto: __AUTO__, rate: __RATE__};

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

  // Відео у вкладених iframe недоступні напряму: передаємо команду кадрам через postMessage.
  function forward(msg) {
    for (var i = 0; i < window.frames.length; i++) {
      try { window.frames[i].postMessage(msg, '*'); } catch (_) {}
    }
  }
  function fullscreenIsFrame() { var fs = fsElement(); return !!fs && fs.tagName === 'IFRAME'; }

  function applyRate() {
    vids().forEach(function (v) { try { v.playbackRate = st.rate; } catch (_) {} });
  }

  function configure(auto, rate) {
    st.auto = !!auto;
    st.rate = rate > 0 ? rate : 1;
    applyRate();
    forward({__dmuVideo: 'cfg', auto: st.auto, rate: st.rate});
  }

  function seek(sec) {
    if (fullscreenIsFrame()) return forward({__dmuVideo: 'seek', sec: sec});
    var v = pick();
    if (v) {
      var end = isFinite(v.duration) ? v.duration : Number.MAX_VALUE;
      try { v.currentTime = Math.max(0, Math.min(end, v.currentTime + sec)); } catch (_) {}
    } else forward({__dmuVideo: 'seek', sec: sec});
  }

  function toggle() {
    if (fullscreenIsFrame()) return forward({__dmuVideo: 'toggle'});
    var v = pick();
    if (v) { try { v.paused ? v.play() : v.pause(); } catch (_) {} }
    else forward({__dmuVideo: 'toggle'});
  }

  window.__dmuVideo = {configure: configure, seek: seek, toggle: toggle, state: st};

  window.addEventListener('message', function (e) {
    var d = e.data;
    if (!d || d.__dmuVideo === undefined || e.source !== window.parent) return;
    if (d.__dmuVideo === 'cfg') configure(d.auto, d.rate);
    else if (d.__dmuVideo === 'seek') seek(Number(d.sec) || 0);
    else if (d.__dmuVideo === 'toggle') toggle();
  });

  // Швидкість: застосовуємо при готовності та початку відтворення (сайти часто скидають її самі).
  function onMedia(e) {
    var v = e.target;
    if (!(v instanceof HTMLVideoElement)) return;
    if (st.rate !== 1 && v.playbackRate !== st.rate) { try { v.playbackRate = st.rate; } catch (_) {} }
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
})();
