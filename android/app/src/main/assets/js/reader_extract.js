(function () {
  var MAXB = __MAX_BLOCKS__, MAXC = __MAX_CHARS__;
  var BAD = /(^|[\s_-])(comment|comments|sidebar|share|sharing|social|promo|advert|ads|ad-|related|recommend|newsletter|subscribe|cookie|consent|footer|menu|nav|breadcrumb|popup|modal|toolbar|paywall)([\s_-]|$)/i;
  var SKIP = {SCRIPT:1,STYLE:1,NOSCRIPT:1,NAV:1,ASIDE:1,FOOTER:1,FORM:1,IFRAME:1,BUTTON:1,SVG:1,CANVAS:1,SELECT:1,INPUT:1,TEXTAREA:1,TEMPLATE:1,DIALOG:1,VIDEO:1,AUDIO:1,OBJECT:1,EMBED:1,HEADER:1};
  function text(e) { return (e.textContent || '').replace(/\s+/g, ' ').trim(); }
  function hidden(e) { var s = getComputedStyle(e); return s.display === 'none' || s.visibility === 'hidden'; }
  function bad(e) { return SKIP[e.tagName] || BAD.test((e.className && e.className.baseVal === undefined ? e.className : '') + ' ' + (e.id || '')) || hidden(e); }

  function pickRoot() {
    var sel = ['article', '[itemprop="articleBody"]', '[role="main"]', 'main', '#content', '.post-content', '.entry-content', '.article-body'];
    for (var i = 0; i < sel.length; i++) {
      var list = document.querySelectorAll(sel[i]);
      for (var j = 0; j < list.length; j++) { if (text(list[j]).length > 600) return list[j]; }
    }
    var scores = new Map(), best = null, bestScore = 0, ps = document.querySelectorAll('p');
    for (var k = 0; k < ps.length; k++) {
      var t = text(ps[k]); if (t.length < 60 || bad(ps[k].parentElement || ps[k])) continue;
      var score = 1 + t.split(',').length + Math.min(3, Math.floor(t.length / 100));
      var parent = ps[k].parentElement, grand = parent && parent.parentElement;
      if (parent) scores.set(parent, (scores.get(parent) || 0) + score);
      if (grand) scores.set(grand, (scores.get(grand) || 0) + score / 2);
    }
    scores.forEach(function (v, e) { if (v > bestScore) { bestScore = v; best = e; } });
    return best || document.body;
  }

  function runs(e) {
    var out = [];
    (function walk(n, link) {
      for (var c = n.firstChild; c; c = c.nextSibling) {
        if (c.nodeType === 3) { var t = c.nodeValue.replace(/\s+/g, ' '); if (t.trim() || out.length) out.push(link ? {x: t, h: link} : {x: t}); }
        else if (c.nodeType === 1 && !SKIP[c.tagName] && !hidden(c)) {
          if (c.tagName === 'BR') { out.push({x: ' '}); continue; }
          var href = c.tagName === 'A' ? c.href : null;
          walk(c, href && /^https?:/i.test(href) ? href : link);
        }
      }
    })(e, null);
    if (out.length) { out[0].x = out[0].x.replace(/^\s+/, ''); out[out.length - 1].x = out[out.length - 1].x.replace(/\s+$/, ''); }
    return out.filter(function (r) { return r.x; });
  }

  var blocks = [], chars = 0;
  function push(b, n) { if (blocks.length < MAXB && chars < MAXC) { blocks.push(b); chars += n; } }
  function walkBlocks(root) {
    for (var c = root.firstElementChild; c; c = c.nextElementSibling) {
      if (blocks.length >= MAXB || chars >= MAXC) return;
      if (bad(c)) continue;
      var tag = c.tagName;
      if (/^H[1-6]$/.test(tag)) {
        var h = text(c); if (h) push({t: 'h', l: Math.min(4, Math.max(2, +tag[1])), x: h}, h.length);
      } else if (tag === 'P') {
        var r = runs(c), n = r.reduce(function (s, x) { return s + x.x.length; }, 0); if (n > 0) push({t: 'p', r: r}, n);
      } else if (tag === 'BLOCKQUOTE') {
        var q = runs(c), qn = q.reduce(function (s, x) { return s + x.x.length; }, 0); if (qn > 0) push({t: 'q', r: q}, qn);
      } else if (tag === 'PRE') {
        var pt = (c.textContent || '').replace(/\s+$/, ''); if (pt) push({t: 'pre', x: pt.slice(0, 5000)}, pt.length);
      } else if (tag === 'UL' || tag === 'OL') {
        var items = [], li = c.children, count = 0;
        for (var i = 0; i < li.length && i < 100; i++) { if (li[i].tagName === 'LI' && !hidden(li[i])) { var lr = runs(li[i]); if (lr.length) { items.push(lr); count += lr.length; } } }
        if (items.length) push({t: tag.toLowerCase(), i: items}, count * 20);
      } else if (tag === 'IMG' || tag === 'PICTURE') {
        var img = tag === 'IMG' ? c : c.querySelector('img');
        if (img && img.src && img.naturalWidth !== 1 && (img.naturalWidth === 0 || img.naturalWidth >= 120)) push({t: 'img', s: img.currentSrc || img.src, a: img.alt || ''}, 10);
      } else if (tag === 'FIGURE') {
        var fi = c.querySelector('img'), cap = c.querySelector('figcaption');
        if (fi && fi.src && (fi.naturalWidth === 0 || fi.naturalWidth >= 120)) push({t: 'img', s: fi.currentSrc || fi.src, a: fi.alt || '', c: cap ? text(cap) : ''}, 10);
      } else {
        walkBlocks(c);
      }
    }
  }

  var root = pickRoot();
  walkBlocks(root);
  var h1 = document.querySelector('h1');
  var meta = function (n) { var m = document.querySelector('meta[name="' + n + '"],meta[property="' + n + '"]'); return m ? (m.getAttribute('content') || '') : ''; };
  var by = meta('author') || meta('article:author') || (document.querySelector('[rel="author"],.byline,.author') || {textContent: ''}).textContent;
  var total = blocks.reduce(function (s, b) { return s + (b.t === 'p' || b.t === 'q' ? b.r.reduce(function (a, x) { return a + x.x.length; }, 0) : b.t === 'h' || b.t === 'pre' ? (b.x || '').length : 0); }, 0);
  return JSON.stringify({
    title: (h1 && text(h1).length > 8 ? text(h1) : document.title) || document.title,
    byline: (by || '').replace(/\s+/g, ' ').trim().slice(0, 120),
    site: meta('og:site_name') || location.hostname,
    lang: document.documentElement.lang || '',
    blocks: blocks, chars: total
  });
})()