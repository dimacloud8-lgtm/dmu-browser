(function () {
  var MAXC = __MAX_CHARS__, MAXS = __MAX_SELECTION__;
  function norm(s) { return (s || '').replace(/\u00a0/g, ' ').replace(/[ \t]+/g, ' ').replace(/\n\s*\n\s*\n+/g, '\n\n').trim(); }
  // Основний вміст: <article>/<main>/[role=main]; якщо їх немає або вони порожні — вся сторінка.
  var root = document.querySelector('article') || document.querySelector('main') || document.querySelector('[role="main"]') || document.body;
  var text = norm(root ? root.innerText : '');
  if (text.length < 400 && document.body) text = norm(document.body.innerText);
  var sel = '';
  try { sel = norm(String(window.getSelection ? window.getSelection() : '')); } catch (_) {}
  return JSON.stringify({
    title: (document.title || '').slice(0, 300),
    text: text.slice(0, MAXC * 2),
    selection: sel.slice(0, MAXS)
  });
})();
