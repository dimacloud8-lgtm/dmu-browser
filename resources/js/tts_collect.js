(function () {
  var MAXP = __MAX_PARAS__, MAXC = __MAX_CHARS__;
  var SKIP = {SCRIPT:1,STYLE:1,NOSCRIPT:1,NAV:1,ASIDE:1,FOOTER:1,FORM:1,IFRAME:1,BUTTON:1,SVG:1,CANVAS:1,SELECT:1,INPUT:1,TEXTAREA:1,TEMPLATE:1,DIALOG:1};
  var BLOCK = 'h1,h2,h3,h4,h5,h6,p,li,blockquote,figcaption,dd,dt,pre';
  function norm(s) { return (s || '').replace(/\s+/g, ' ').trim(); }
  function skipped(e) {
    for (var n = e; n && n !== document.body; n = n.parentElement) {
      if (SKIP[n.tagName]) return true;
      if (n.getAttribute && n.getAttribute('aria-hidden') === 'true') return true;
    }
    var s = getComputedStyle(e);
    return s.display === 'none' || s.visibility === 'hidden';
  }
  if (window.__dmuTts && window.__dmuTts.clear) { try { window.__dmuTts.clear(); } catch (_) {} }
  var tts = {
    els: [], cur: -1,
    hl: function (i) {
      this.un();
      var e = this.els[i];
      if (!e) return;
      e.__dmuOld = [e.style.getPropertyValue('background-color'), e.style.getPropertyPriority('background-color')];
      e.style.setProperty('background-color', 'rgba(255,214,0,.4)', 'important');
      this.cur = i;
      try { e.scrollIntoView({block: 'center', behavior: 'smooth'}); } catch (_) {}
    },
    un: function () {
      var e = this.els[this.cur];
      if (e && e.__dmuOld) {
        e.style.removeProperty('background-color');
        if (e.__dmuOld[0]) e.style.setProperty('background-color', e.__dmuOld[0], e.__dmuOld[1]);
        e.__dmuOld = null;
      }
      this.cur = -1;
    },
    clear: function () { this.un(); this.els = []; }
  };
  window.__dmuTts = tts;
  var paras = [], total = 0, list = document.querySelectorAll(BLOCK);
  for (var i = 0; i < list.length && paras.length < MAXP && total < MAXC; i++) {
    var e = list[i];
    if (e.querySelector(BLOCK) || skipped(e)) continue;   // лише «листові» блоки, щоб не читати двічі
    var t = norm(e.innerText || e.textContent);
    if (t.length < 2 || !/[\p{L}\p{N}]/u.test(t)) continue;
    tts.els.push(e);
    paras.push(t);
    total += t.length;
  }
  return JSON.stringify({lang: document.documentElement.lang || '', title: document.title || '', paras: paras});
})();
