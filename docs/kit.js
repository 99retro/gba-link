// The site's kit, as on the Link's own page: the language key (flag, name, the list under it) and the page's own
// question box in place of the browser's confirm() and prompt(). Its look is in kit.css, its pictures in sprites.css.
const LANG_NAMES = {pt: "Português", en: "English", es: "Español", fr: "Français", de: "Deutsch", it: "Italiano", pl: "Polski", ro: "Română",
  sv: "Svenska", el: "Ελληνικά", ru: "Русский", ja: "日本語", zh: "简体中文", "zh-Hant": "繁體中文"};

// Loaded in <head>: picks the page's language before it is drawn, and hides the page until its texts are in.: ?lang=, else the one picked here before, else the browser's, else English.
function langWanted() {
  const ok = c => c && LANG_NAMES[c] ? c : null;
  let q = null, s = null;
  try { q = new URLSearchParams(location.search).get("lang"); s = localStorage.getItem("lang"); } catch (e) {}
  const nav = (navigator.languages || [navigator.language || "en"]).map(l => /^zh-(tw|hk|mo|hant)/i.test(l) ? "zh-Hant" : l.slice(0, 2).toLowerCase());
  return ok(q) || ok(s) || nav.map(ok).find(Boolean) || "en";
}
const LANGUAGE = langWanted();
if (LANGUAGE != "en") { const r = document.documentElement; r.lang = LANGUAGE == "pt" ? "pt-BR" : LANGUAGE; r.setAttribute("translate", "no"); r.classList.add("wait"); }

// Lays lang/<LANGUAGE>.json over the page (data-i: inner HTML, data-i-alt: alt, data-i-by: data-by), then
// fires "texts" and shows the page. done(t) gets the texts ({} in English).
function langLoad(done) {
  const root = document.documentElement, show = t => { root.classList.remove("wait"); if (done) done(t); window.dispatchEvent(new Event("texts")); };
  if (LANGUAGE == "en") return show({});
  const late = setTimeout(() => root.classList.remove("wait"), 2500);
  fetch("lang/" + LANGUAGE + ".json").then(r => r.json()).then(t => {
    document.querySelectorAll("[data-i]").forEach(e => { const v = t[e.dataset.i]; if (v) e.innerHTML = v; });
    document.querySelectorAll("[data-i-alt]").forEach(e => { const v = t[e.dataset.iAlt]; if (v) e.alt = v; });
    document.querySelectorAll("[data-i-by]").forEach(e => { const v = t[e.dataset.iBy]; if (v) e.dataset.by = v; });
    const d = document.querySelector('meta[name="description"]'); if (d && t.meta_description) d.content = t.meta_description;
    clearTimeout(late); show(t);
  }).catch(() => { clearTimeout(late); show({}); });
}

// box: an empty element; now: the code shown; pick(code): called with the code picked.
function langKey(box, now, pick) {
  box.classList.add("pick");
  box.innerHTML = '<button class="tool" type="button" aria-haspopup="true" aria-expanded="false" aria-label="Language"><i class="lflag"></i><span></span><i class="caret"></i></button>' +
    '<div class="pick-list" role="menu" hidden>' + Object.keys(LANG_NAMES).map(c => '<button type="button" role="menuitemradio" lang="' + c + '" data-lang="' + c +
    '"><i class="lflag" style="background-image:var(--px-flag-' + c + ')"></i>' + LANG_NAMES[c] + "</button>").join("") + "</div>";
  const key = box.firstChild, list = box.lastChild, show = on => { list.hidden = !on; key.setAttribute("aria-expanded", on); };
  key.querySelector(".lflag").style.backgroundImage = "var(--px-flag-" + now + ")";
  key.querySelector("span").textContent = LANG_NAMES[now];
  list.querySelectorAll("button").forEach(b => b.setAttribute("aria-checked", b.dataset.lang == now));
  key.onclick = e => { e.stopPropagation(); show(list.hidden); };
  list.onclick = e => { const b = e.target.closest("button"); if (b) { show(false); try { localStorage.setItem("lang", b.dataset.lang); } catch (x) {} pick(b.dataset.lang); } };
  document.addEventListener("click", () => show(false));
  document.addEventListener("keydown", e => { if (e.key == "Escape") show(false); });
}

// The page's question box. ask(text) resolves true or false; with {value} it asks for a line of text and resolves
// it, or null when cancelled. ok/cancel: the keys' names in the page's language.
function ask(text, opt = {}) {
  let d = document.getElementById("ask");
  if (!d) {
    d = document.createElement("dialog"); d.id = "ask";
    d.innerHTML = '<form method="dialog"><h2></h2><p></p><input name="v" autocomplete="off"><div class="keys"><button class="btn b" value="no"></button><button class="btn" value="yes"></button></div></form>';
    document.body.appendChild(d);
  }
  const [h, p, input, no, yes] = d.querySelectorAll("h2,p,input,button");
  h.textContent = opt.title || "?"; p.textContent = text;
  no.textContent = opt.cancel || "Cancel"; yes.textContent = opt.ok || "OK";
  input.hidden = opt.value === undefined; input.value = opt.value || "";
  return new Promise(done => {
    d.returnValue = "";
    d.onclose = () => done(opt.value === undefined ? d.returnValue == "yes" : d.returnValue == "yes" ? input.value : null);
    d.showModal(); (input.hidden ? no : input).focus();
  });
}
