(function () {
  var st = window.__dmuTr;
  if (!st) return 0;
  for (var i = 0; i < st.nodes.length; i++) { if (st.nodes[i].isConnected) st.nodes[i].nodeValue = st.orig[i]; }
  document.title = st.title;
  window.__dmuTr = null;
  return st.nodes.length;
})()