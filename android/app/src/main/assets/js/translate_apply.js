(function (tr, title) {
  var st = window.__dmuTr;
  if (!st) return 0;
  var count = 0;
  for (var i = 0; i < st.nodes.length && i < tr.length; i++) {
    var node = st.nodes[i];
    if (!node.isConnected || !tr[i]) continue;
    var o = st.orig[i], lead = o.match(/^\s*/)[0], trail = o.match(/\s*$/)[0];
    node.nodeValue = lead + tr[i] + trail;
    count++;
  }
  if (title) document.title = title;
  return count;
})(__TRANSLATIONS__, __TITLE__)