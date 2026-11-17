(function () {
  var st = window.__dmuTr;
  if (st) {  // translating again: restore first
    for (var r = 0; r < st.nodes.length; r++) { if (st.nodes[r].isConnected) st.nodes[r].nodeValue = st.orig[r]; }
    document.title = st.title;
  }
  var skip = {SCRIPT:1, STYLE:1, NOSCRIPT:1, TEXTAREA:1, CODE:1, PRE:1, SVG:1, CANVAS:1, IFRAME:1, OPTION:1, SELECT:1, INPUT:1};
  var walker = document.createTreeWalker(document.body || document.documentElement, NodeFilter.SHOW_TEXT, {
    acceptNode: function (n) {
      var p = n.parentElement;
      if (!p || skip[p.tagName] || p.isContentEditable || p.closest('[translate="no"],.notranslate')) return NodeFilter.FILTER_REJECT;
      return /\p{L}/u.test(n.nodeValue) ? NodeFilter.FILTER_ACCEPT : NodeFilter.FILTER_REJECT;
    }
  });
  var nodes = [], orig = [], texts = [], total = 0;
  while (walker.nextNode()) {
    var n = walker.currentNode, t = n.nodeValue.replace(/\s+/g, ' ').trim();
    if (!t) continue;
    total += t.length;
    if (total > __MAX_PAGE_CHARS__ || nodes.length >= 4000) break;
    nodes.push(n); orig.push(n.nodeValue); texts.push(t);
  }
  window.__dmuTr = { nodes: nodes, orig: orig, title: document.title };
  return JSON.stringify({ title: document.title, texts: texts });
})()