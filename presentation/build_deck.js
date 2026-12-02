// Builds presentation/Presentation_PCI_IRA.pptx from code (pptxgenjs).
// Run from presentation/ after `ctest` (reads app/build/vignette_results.md):  npm install && node build_deck.js
// The build FAILS when:
//  - a source key is unknown or not verified in app/data/references.json;
//  - a main slide shows more words than its cap (every text box and table cell counts; only the citation footer and
//    numbered badges are excluded). Default cap 30; tables/diagrams declare a higher cap explicitly;
//  - speaker notes fall outside 80–150 words.
"use strict";
const fs = require("fs");
const path = require("path");
const pptxgen = require("pptxgenjs");
const sharp = require("sharp");

const ROOT = path.resolve(__dirname, "..");
const SCREENS = path.join(__dirname, "assets", "screens");
const OUT = path.join(__dirname, "Presentation_PCI_IRA.pptx");
const REFS = Object.fromEntries(
  JSON.parse(fs.readFileSync(path.join(ROOT, "app/data/references.json"), "utf8")).map((r) => [r.key, r]));

const THEME = {
  name: "INES Clinique",
  headFontFace: "Calibri",
  bodyFontFace: "Calibri",
  colors: {
    dk1: "0F172A", lt1: "FFFFFF", dk2: "0F3D4C", lt2: "EEF3F6",
    accent1: "0E7C86", // teal: the one accent
    accent2: "B42318", // Bloquante (same red as the app)
    accent3: "B45309", // Avertissement
    accent4: "1D4ED8", // Information
    accent5: "027A48", // conforme
    accent6: "64748B", // muted text
    hlink: "0E7C86", folHlink: "64748B",
  },
};
const HEX = THEME.colors;

const pres = new pptxgen();
pres.layout = "LAYOUT_WIDE"; // 13.333 x 7.5 in
pres.author = "Équipe projet INES";
pres.title = "Produits de contraste iodés et IRA post-contraste en scanner cérébral";
pres.theme = { headFontFace: THEME.headFontFace, bodyFontFace: THEME.bodyFontFace };
const C = pres.SchemeColor;
const W = 13.333, M = 0.6, CW = W - 2 * M;

// ---------- layouts ----------
pres.defineSlideMaster({
  title: "TITRE",
  background: { color: HEX.dk2 },
  objects: [
    { placeholder: { options: { name: "title", type: "title", x: M, y: 1.2, w: 7.4, h: 2.2, fontSize: 40, bold: true, color: C.background1, valign: "bottom", margin: 0 }, text: "" } },
    { placeholder: { options: { name: "body", type: "body", x: M, y: 3.6, w: 7.2, h: 1.0, fontSize: 22, color: C.background2, valign: "top", margin: 0 }, text: "" } },
  ],
});
pres.defineSlideMaster({
  title: "CONTENU",
  background: { color: HEX.lt1 },
  margin: [0.5, M, 0.7, M],
  objects: [
    { placeholder: { options: { name: "title", type: "title", x: M, y: 0.45, w: CW, h: 0.8, fontSize: 32, bold: true, color: C.text2, align: "left", valign: "top", margin: 0 }, text: "" } },
    { placeholder: { options: { name: "source", type: "body", x: M, y: 6.98, w: 11.2, h: 0.32, fontSize: 12, color: C.accent6, valign: "middle", margin: 0 }, text: "" } },
  ],
  slideNumber: { x: 12.25, y: 6.98, w: 0.5, h: 0.32, fontSize: 12, color: HEX.accent6, align: "right" },
});

// ---------- word budget, notes, citations ----------
const errors = [];
const words = (s) => (String(s).match(/[\p{L}\p{N}]+/gu) || []).length;
const runWords = (t) => (Array.isArray(t) ? t.reduce((n, r) => n + words(r.text || ""), 0) : words(t));
let slideNo = 0;

// Wraps a slide so every addText / addTable call is counted (except the citation footer). s.raw adds uncounted text.
function track(s, label, cap) {
  const addText = s.addText.bind(s), addTable = s.addTable.bind(s);
  s.count = 0;
  s.raw = addText;
  s.addText = (t, o = {}) => { if (o.placeholder !== "source") s.count += runWords(t); return addText(t, o); };
  s.addTable = (rows, o) => {
    for (const r of rows) for (const c of r) s.count += words(typeof c === "string" ? c : c.text || "");
    return addTable(rows, o);
  };
  s.check = () => { if (s.count > cap) errors.push(`slide ${label}: ${s.count} words > cap ${cap}`); };
  return s;
}

function checkNotes(label, notes) {
  const n = words(notes);
  if (n < 80 || n > 150) errors.push(`slide ${label}: notes ${n} words (80–150)`);
}

// Numbered citations by order of first appearance; only verified references can be cited.
const citeOrder = [];
function cite(keys, extra) {
  const nums = [];
  for (const k of keys) {
    if (k === "PROJET") continue;
    const r = REFS[k];
    if (!r) throw new Error(`unknown source key ${k}`);
    if (!r.verified) throw new Error(`unverified source ${k} cannot go on a slide`);
    if (!citeOrder.includes(k)) citeOrder.push(k);
    nums.push(citeOrder.indexOf(k) + 1);
  }
  const parts = [];
  if (nums.length) parts.push(`[${[...new Set(nums)].sort((a, b) => a - b).join(", ")}]`);
  if (extra) parts.push(extra);
  return parts.join(" · ");
}

let pending = null;
function close() { if (pending) { pending.check(); pending = null; } }

function content({ section, title, keys = [], extra, notes, cap = 30 }) {
  close();
  slideNo += 1;
  const s = track(pres.addSlide({ masterName: "CONTENU", sectionTitle: section }), slideNo, cap);
  s.addText(title, { placeholder: "title" });
  const footer = cite(keys, extra);
  if (footer) s.addText(footer, { placeholder: "source" });
  s.addNotes(notes);
  checkNotes(slideNo, notes);
  pending = s;
  return s;
}

// ---------- drawing helpers ----------
function txt(s, text, opts) {
  s.addText(Array.isArray(text) ? text : [{ text }], { fontSize: 20, color: C.text1, valign: "top", margin: 0.05, isTextBox: true, ...opts });
}

function card(s, { x, y, w, h, fill = C.background2, transparency = 0, name }) {
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, {
    x, y, w, h, rectRadius: 0.08, fill: { color: fill, transparency }, line: { color: fill, transparency }, objectName: name,
  });
}

// Numbered circle: the deck's visual motif (not counted as words).
function badge(s, x, y, label, color = C.accent1, d = 0.5) {
  s.addShape(pres.shapes.OVAL, { x, y, w: d, h: d, fill: { color }, line: { color } });
  s.raw(String(label), { x, y, w: d, h: d, fontSize: 16, bold: true, color: C.background1, align: "center", valign: "middle", margin: 0, isTextBox: true });
}

function stat(s, { x, y, w, big, label, color = C.accent1 }) {
  card(s, { x, y, w, h: 2.6, name: `stat-${label}` });
  s.addText(big, { x, y: y + 0.25, w, h: 1.3, fontSize: 54, bold: true, color, align: "center", valign: "middle", margin: 0, isTextBox: true });
  txt(s, label, { x: x + 0.15, y: y + 1.65, w: w - 0.3, h: 0.8, align: "center" });
}

async function crop(file, [left, top, right, bottom]) {
  const buf = await sharp(path.join(SCREENS, file)).extract({ left, top, width: right - left, height: bottom - top }).png().toBuffer();
  return { data: "image/png;base64," + buf.toString("base64"), ratio: (bottom - top) / (right - left) };
}

async function shot(s, file, box, { x, y, w, h, alt }) {
  const img = await crop(file, box);
  let iw = w, ih = w * img.ratio;
  if (ih > h) { ih = h; iw = h / img.ratio; }
  s.addImage({ data: img.data, x, y, w: iw, h: ih, altText: alt });
  s.addShape(pres.shapes.RECTANGLE, { x, y, w: iw, h: ih, fill: { type: "none" }, line: { color: HEX.accent6, width: 0.75 } });
}

function table(s, rows, opts) {
  s.addTable(rows, { fontSize: 16, color: HEX.dk1, border: { type: "solid", pt: 0.75, color: "CBD5E1" }, valign: "middle", margin: 0.08, ...opts });
}
const th = (t, extra = {}) => ({ text: t, options: { bold: true, color: HEX.lt1, fill: { color: HEX.dk2 }, ...extra } });
const rh = (t) => th(t, { fill: { color: HEX.accent1 } });

// ---------- deck ----------
async function build() {
  const S = {
    open: "Ouverture",
    ctx: "1) Contexte et problématique",
    gen: "2) Généralités",
    art: "3) État de l'art",
    app: "4) Conception de l'application",
    persp: "5) Perspectives",
    ann: "Annexes",
  };

  // 1 — Titre + plan
  pres.addSection({ title: S.open });
  {
    slideNo += 1;
    const s = track(pres.addSlide({ masterName: "TITRE", sectionTitle: S.open }), slideNo, 40);
    s.addText("Produits de contraste iodés en scanner cérébral", { placeholder: "title" });
    s.addText("Du risque rénal à une aide à la décision traçable", { placeholder: "body" });
    s.addText("Équipe projet INES · Encadrement : Dr DKHIL · Décembre 2026", {
      x: M, y: 6.3, w: 7.4, h: 0.4, fontSize: 16, color: C.background2, margin: 0, isTextBox: true });
    s.addText("Plan", { x: 8.7, y: 1.2, w: 4, h: 0.5, fontSize: 22, bold: true, color: C.background1, margin: 0, isTextBox: true });
    ["Contexte", "Généralités", "État de l'art", "L'application", "Perspectives"].forEach((p, i) => {
      const y = 1.9 + i * 0.85;
      badge(s, 8.7, y, i + 1, C.accent1, 0.55);
      s.addText(p, { x: 9.45, y, w: 3.5, h: 0.55, fontSize: 20, color: C.background1, valign: "middle", margin: 0, isTextBox: true });
    });
    const notes = "Bonjour. Notre projet porte sur la gestion des produits de contraste iodés en scanner cérébral, avec un fil conducteur précis : l'insuffisance rénale aiguë post-contraste. Nous suivons le plan demandé : le contexte et la problématique, les généralités sur les produits iodés et sur l'insuffisance rénale aiguë, un état de l'art des outils existants, la conception de notre application, et enfin les perspectives. Toutes les captures d'écran viennent de l'application elle-même, sur des patients synthétiques : aucune donnée réelle n'est utilisée. Chaque affirmation clinique est reliée à sa source : les numéros entre crochets, en bas des diapositives, renvoient aux références en fin de présentation.";
    s.addNotes(notes); checkNotes(slideNo, notes);
    pending = s;
  }

  // 2 — Contexte
  pres.addSection({ title: S.ctx });
  {
    const s = content({
      section: S.ctx, title: "Code AVC : deux injections en quelques minutes", keys: ["DKHIL-2026", "NEURO-FICHES", "CIRTACI-REIN-2.4"],
      notes: "En neuro-imagerie d'urgence, l'alerte AVC déclenche une chaîne d'examens injectés : un angioscanner des troncs supra-aortiques, puis un scanner de perfusion cérébrale, avant la décision de thrombolyse ou de thrombectomie. Les deux injections se font en quelques minutes, par voie veineuse. Chaque minute de retard compte pour le patient, mais chaque injection comporte des risques. Nous en retenons quatre : l'insuffisance rénale aiguë post-contraste, les réactions d'hypersensibilité, les erreurs de protocole comme un débit incompatible avec le cathéter, et le manque de traçabilité du lot et du volume injecté. Le défi est donc de sécuriser sans ralentir.",
    });
    ["Alerte AVC", "Angioscanner TSA\n80 mL", "Perfusion\n50 mL", "Décision"].forEach((t, i) => {
      const x = M + i * 3.1;
      card(s, { x, y: 1.6, w: 2.7, h: 1.4, fill: i === 0 ? C.text2 : C.background2, name: `etape-${i}` });
      txt(s, t, { x: x + 0.1, y: 1.65, w: 2.5, h: 1.3, align: "center", valign: "middle", bold: i === 0, color: i === 0 ? C.background1 : C.text1, fontSize: 22 });
      if (i < 3) s.addShape(pres.shapes.RIGHT_ARROW, { x: x + 2.75, y: 2.1, w: 0.3, h: 0.4, fill: { color: C.accent1 }, line: { color: C.accent1 } });
    });
    [["IRA post-contraste", C.accent2], ["Hypersensibilité", C.accent2], ["Erreur de protocole", C.accent3], ["Traçabilité", C.accent4]].forEach(([t, col], i) => {
      const x = M + i * 3.1;
      card(s, { x, y: 3.7, w: 2.7, h: 2.2, fill: col, transparency: 88, name: `risque-${i}` });
      badge(s, x + 0.25, 3.95, i + 1, col);
      txt(s, t, { x: x + 0.2, y: 4.7, w: 2.4, h: 1.0, bold: true, color: col, fontSize: 20 });
    });
  }

  // 3 — Problématique
  {
    const s = content({
      section: S.ctx, title: "Sécuriser l'injection sans ralentir l'urgence", keys: ["PROJET"], extra: "Cas synthétique tiré du quiz du cours",
      notes: "Notre problématique tient en une question : comment sécuriser l'injection sans ralentir l'urgence ? Nous en tirons trois objectifs : évaluer le risque rénal avant l'examen, détecter une insuffisance rénale aiguë déjà en cours, et assurer le suivi après l'injection. Nos critères de réussite sont mesurables : aucune contre-indication manquée sur les cas tests, aucun champ obligatoire ajouté dans le parcours Code AVC, et chaque alerte reliée à sa source. Voici un cas tiré du quiz du cours. Monsieur Mongi, cinquante ans, hypertendu, diabétique sous metformine, avec un débit de filtration estimé à 29, doit passer un scanner en urgence. Peut-on injecter ? Gardez votre réponse : l'application la donnera en fin de présentation.",
    });
    ["Évaluer avant", "Détecter une IRA en cours", "Suivre après"].forEach((o, i) => {
      badge(s, M, 1.85 + i * 1.3, i + 1);
      txt(s, o, { x: M + 0.75, y: 1.85 + i * 1.3, w: 5.4, h: 0.55, fontSize: 24, valign: "middle" });
    });
    card(s, { x: 7.3, y: 1.6, w: 5.43, h: 4.9, fill: C.text2, name: "cas-quiz" });
    txt(s, "M. Mongi, 50 ans\nDFGe 29 · metformine\nUrgence", { x: 7.65, y: 1.95, w: 4.8, h: 2.0, fontSize: 26, color: C.background1, paraSpaceAfter: 6 });
    txt(s, "Peut-on injecter ?", { x: 7.65, y: 4.6, w: 4.8, h: 0.8, fontSize: 32, bold: true, color: C.background1 });
  }

  // 4 — Biophysique
  pres.addSection({ title: S.gen });
  {
    const s = content({
      section: S.gen, title: "L'iode rend le sang visible aux rayons X", keys: ["CIRTACI-REIN-2.4", "DKHIL-2026", "NEURO-FICHES"], extra: "Constantes physiques de l'iode",
      notes: "Les produits de contraste iodés doivent leur effet à l'atome d'iode, de numéro atomique 53. Son seuil d'absorption K se situe à 33,2 kiloélectronvolts : quand l'énergie des photons se rapproche de ce seuil, l'effet photoélectrique augmente, et l'atténuation aussi. Le sang chargé en iode apparaît alors plus dense, ce qui se mesure en unités Hounsfield. Les produits diffèrent aussi par leur osmolalité. Les produits de haute osmolalité ne sont plus utilisés, comme le rappelle le CIRTACI, et l'application les bloque. Seuls les produits de basse osmolalité ou iso-osmolaires sont proposés. En neuro-imagerie, les fiches et le Docteur DKHIL demandent au moins 350 milligrammes d'iode par millilitre.",
    });
    stat(s, { x: M, y: 1.7, w: 3.8, big: "Z = 53", label: "Numéro atomique" });
    stat(s, { x: M + 4.17, y: 1.7, w: 3.8, big: "33,2 keV", label: "Seuil K" });
    stat(s, { x: M + 8.33, y: 1.7, w: 3.8, big: "≥ 350", label: "mg I/mL en neuro" });
    card(s, { x: M, y: 4.8, w: CW, h: 1.0, fill: C.accent1, transparency: 85, name: "osmolalite" });
    txt(s, "Basse osmolalité ou iso-osmolaire uniquement", { x: M + 0.3, y: 4.8, w: CW - 0.6, h: 1.0, valign: "middle", bold: true, color: C.text2, fontSize: 22 });
  }

  // 5 — Définition IRA
  {
    const s = content({
      section: S.gen, title: "IRA post-contraste : la définition KDIGO", keys: ["KDIGO-KHWAJA-2012", "CIRTACI-REIN-2.4", "ACR-NKF-2020"],
      notes: "L'insuffisance rénale aiguë post-contraste reprend la définition KDIGO 2012 : une hausse de la créatininémie d'au moins 26,5 micromoles par litre, ou d'au moins une fois et demie la valeur de base, dans les 48 à 72 heures après l'injection. Les trois stades KDIGO sont en annexe. Les termes comptent : IRA post-contraste est le terme général. Le consensus ACR et NKF distingue l'IRA associée au contraste, simplement coïncidente, de l'IRA réellement induite par le contraste, devenue rare. C'est pourquoi notre application écrit toujours causalité non établie. Côté mécanismes, le CIRTACI décrit une tubulopathie aiguë par mécanisme ischémique et par toxicité cellulaire directe.",
    });
    card(s, { x: M, y: 1.7, w: CW, h: 2.2, fill: C.text2, name: "definition" });
    s.addText("+26,5 µmol/L ou ×1,5", { x: M, y: 1.85, w: CW, h: 1.2, fontSize: 54, bold: true, color: C.background1, align: "center", valign: "middle", margin: 0, isTextBox: true });
    txt(s, "en 48–72 h", { x: M, y: 3.05, w: CW, h: 0.7, align: "center", color: C.background2, fontSize: 26 });
    [["IRA-PC", "terme général"], ["CA-AKI", "associée"], ["CI-AKI", "induite, rare"]].forEach(([a, b], i) => {
      const x = M + i * 4.17;
      card(s, { x, y: 4.4, w: 3.8, h: 1.6, name: a });
      txt(s, a, { x: x + 0.25, y: 4.55, w: 3.3, h: 0.6, bold: true, color: C.accent1, fontSize: 26 });
      txt(s, b, { x: x + 0.25, y: 5.2, w: 3.3, h: 0.6 });
    });
  }

  // 6 — Facteurs de risque
  {
    const s = content({
      section: S.gen, title: "Peu de vrais facteurs de risque", keys: ["CIRTACI-REIN-2.4", "ESUR-PCAKI-1", "ACR-NKF-2020"],
      notes: "Le CIRTACI retient peu de facteurs de risque. Côté patient : l'insuffisance rénale chronique préexistante, une insuffisance rénale aiguë connue ou suspectée, et la déshydratation marquée. Côté procédure : les fortes doses en intra-artériel de premier passage, les produits de haute osmolalité, et les injections multiples dans les 48 à 72 heures. Point important : le diabète, l'âge et la metformine ne sont pas des facteurs indépendants. Ils ne comptent qu'associés à une insuffisance rénale. L'application les affiche donc en grisé, comme questions de dépistage. Enfin, l'ESUR et le consensus ACR et NKF soulignent que le risque a été surestimé, faute de groupes contrôles.",
    });
    card(s, { x: M, y: 1.6, w: 6.6, h: 4.9, fill: C.accent2, transparency: 90, name: "reconnus" });
    txt(s, "Reconnus", { x: M + 0.3, y: 1.8, w: 6, h: 0.6, bold: true, color: C.accent2, fontSize: 26 });
    txt(s, ["IRC", "IRA", "Déshydratation", "IA 1er passage", "Injections répétées"].map((t, i, a) => ({ text: t, options: { bullet: true, breakLine: i < a.length - 1 } })),
      { x: M + 0.3, y: 2.5, w: 6, h: 3.8, fontSize: 24, paraSpaceAfter: 8 });
    card(s, { x: 7.53, y: 1.6, w: 5.2, h: 4.9, fill: C.accent6, transparency: 88, name: "non-independants" });
    txt(s, "Non indépendants", { x: 7.83, y: 1.8, w: 4.6, h: 0.6, bold: true, color: C.accent6, fontSize: 26 });
    txt(s, ["Diabète", "Âge", "Metformine", "HTA"].map((t, i, a) => ({ text: t, options: { bullet: true, breakLine: i < a.length - 1 } })),
      { x: 7.83, y: 2.5, w: 4.6, h: 3.8, fontSize: 24, color: C.accent6, paraSpaceAfter: 8 });
  }

  // 7 — Algorithme
  {
    const s = content({
      section: S.gen, title: "L'algorithme appliqué par le moteur", cap: 45, // diagram
      keys: ["CIRTACI-REIN-2.4", "KDIGO-KHWAJA-2012", "CKD-EPI-2021", "SCHWARTZ-2009"],
      notes: "Voici l'algorithme appliqué par le moteur, question par question. Le débit de filtration est estimé par CKD-EPI chez l'adulte et par Schwartz chez l'enfant ; le CIRTACI ne précise pas la version de CKD-EPI, nous avons choisi la version 2021, c'est un choix du projet. Si la créatinine manque en urgence vitale, l'examen n'attend pas : elle est dosée après. Un dosage reste valide trois mois, ou sept jours chez un patient hospitalisé ou aigu. Si l'historique montre une IRA selon KDIGO, le débit estimé n'est pas fiable. En hémodialyse, ni hydratation ni séance supplémentaire. Sous 30 en voie veineuse, avertissement et plan de prévention. Aucune branche ne bloque : l'insuffisance rénale n'est pas une contre-indication formelle.",
    });
    const rows = [
      ["Créatinine ?", "Non", "Urgence : examiner, doser après", C.accent4],
      ["Dosage récent ?", "Non", "Recontrôler", C.accent3],
      ["IRA en cours ?", "Oui", "DFGe non fiable", C.accent3],
      ["Dialyse ?", "Oui", "Pas d'hydratation", C.accent4],
      ["DFGe < 30 ?", "Oui", "Hydratation · metformine · contrôle 48–72 h", C.accent3],
    ];
    rows.forEach(([q, ans, out, col], i) => {
      const y = 1.45 + i * 0.98;
      s.addShape(pres.shapes.FLOWCHART_DECISION, { x: M, y, w: 4.0, h: 0.8, fill: { color: C.background2 }, line: { color: HEX.dk2, width: 1 } });
      s.addText(q, { x: M + 0.3, y, w: 3.4, h: 0.8, fontSize: 18, bold: true, color: C.text2, align: "center", valign: "middle", margin: 0, isTextBox: true });
      s.addShape(pres.shapes.LINE, { x: M + 4.0, y: y + 0.4, w: 1.0, h: 0, line: { color: HEX.dk2, width: 1.5, endArrowType: "triangle" } });
      s.addText(ans, { x: M + 4.05, y: y + 0.02, w: 0.9, h: 0.35, fontSize: 16, bold: true, color: C.text2, align: "center", margin: 0, isTextBox: true });
      card(s, { x: M + 5.05, y: y + 0.05, w: 7.08, h: 0.7, fill: col, transparency: 86, name: `sortie-${i}` });
      s.addText(out, { x: M + 5.25, y: y + 0.05, w: 6.8, h: 0.7, fontSize: 20, color: col, bold: true, valign: "middle", margin: 0, isTextBox: true });
      if (i < 4) s.addShape(pres.shapes.LINE, { x: M + 2.0, y: y + 0.8, w: 0, h: 0.18, line: { color: HEX.dk2, width: 1.5, endArrowType: "triangle" } });
    });
    s.addText("Jamais bloquant pour motif rénal", { x: M, y: 6.35, w: 6.5, h: 0.45, fontSize: 20, bold: true, color: C.text2, margin: 0, isTextBox: true });
    [["Avertissement", C.accent3], ["Information", C.accent4]].forEach(([t, col], i) => {
      const x = 8.3 + i * 2.25;
      s.addShape(pres.shapes.OVAL, { x, y: 6.45, w: 0.25, h: 0.25, fill: { color: col }, line: { color: col } });
      s.addText(t, { x: x + 0.35, y: 6.35, w: 1.9, h: 0.45, fontSize: 16, color: col, bold: true, margin: 0, isTextBox: true });
    });
  }

  // 8 — Recommandations
  {
    const s = content({
      section: S.gen, title: "Les recommandations convergent", cap: 35, // table
      keys: ["CIRTACI-REIN-2.4", "ESUR-PCAKI-2", "ACR-NKF-2020"], extra: "« — » : non traité dans le texte consulté",
      notes: "Ce tableau compare trois textes sur trois points. Le seuil de risque en voie veineuse est le même pour tous : un débit inférieur à 30, ou une insuffisance rénale aiguë. Le consensus ACR et NKF laisse la prophylaxie au cas par cas entre 30 et 44. Pour l'hydratation, le CIRTACI propose 7 à 15 millilitres par kilo de sérum salé ou de bicarbonate, à répartir avant, pendant et après ; l'ESUR donne des débits horaires ; le CIRTACI et l'ESUR ne recommandent pas l'hydratation orale seule. La metformine est arrêtée sous 30, en premier passage artériel ou en cas d'IRA, pendant 48 heures selon le CIRTACI. Un tiret signifie que le texte consulté ne traite pas ce point.",
    });
    const cell = (t) => ({ text: t, options: { fontSize: 22, align: "center" } });
    table(s, [
      [th(""), th("CIRTACI", { align: "center" }), th("ESUR", { align: "center" }), th("ACR–NKF", { align: "center" })],
      [rh("Seuil IV"), cell("< 30 ou IRA"), cell("< 30 ou IRA"), cell("< 30 ou IRA")],
      [rh("Hydratation IV"), cell("7–15 mL/kg"), cell("1 mL/kg/h"), cell("Sérum salé")],
      [rh("Metformine"), cell("Arrêt 48 h"), cell("Arrêt"), cell("—")],
    ], { x: M, y: 1.7, w: CW, colW: [2.53, 3.2, 3.2, 3.2], rowH: [0.7, 1.15, 1.15, 1.15], fontSize: 20 });
  }

  // 9 — Protocoles
  {
    const s = content({
      section: S.gen, title: "Code AVC : voie IV, ≥ 350 mg I/mL", cap: 35, // table
      keys: ["DKHIL-2026", "NEURO-FICHES"], extra: "Fiches 17–21 en annexe",
      notes: "En scanner, l'injection est toujours veineuse ; la voie intra-artérielle concerne l'angiographie conventionnelle, hors de notre périmètre, comme l'a précisé le Docteur DKHIL. Les deux protocoles du Code AVC sont l'angioscanner des troncs supra-aortiques, 80 millilitres à 3 millilitres par seconde sur un cathéter 18 G, et le scanner de perfusion, 50 millilitres à 5 millilitres par seconde sur un 16 G. À 350 milligrammes d'iode par millilitre, cela représente 28 puis 17,5 grammes d'iode. Les fiches 17 à 21, scanner cérébral, angioscanners artériel et veineux et mort encéphalique, sont détaillées en annexe ; le débit de la fiche 17, non chiffré dans la fiche, y est signalé comme choix du projet.",
    });
    const cell = (t) => ({ text: t, options: { fontSize: 22, align: "center" } });
    table(s, [
      [th(""), th("Angioscanner TSA", { align: "center" }), th("Perfusion", { align: "center" })],
      [rh("Volume"), cell("80 mL"), cell("50 mL")],
      [rh("Débit"), cell("3 mL/s"), cell("5 mL/s")],
      [rh("Cathéter"), cell("18 G"), cell("16 G")],
      [rh("Iode"), cell("28 g"), cell("17,5 g")],
    ], { x: M, y: 1.7, w: CW, colW: [3.13, 4.5, 4.5], rowH: [0.7, 0.95, 0.95, 0.95, 0.95], fontSize: 20 });
  }

  // 10 — Calculs
  {
    const s = content({
      section: S.gen, title: "Dose, durée, basse tension", keys: ["CIRTACI-REIN-2.4", "LOWKV-2011", "LOWKV-2017"],
      notes: "Deux calculs reviennent à chaque examen. La dose d'iode est le volume multiplié par la concentration : sur une séance Code AVC, angioscanner puis perfusion, on atteint 45,5 grammes, et c'est ce cumul que le registre de 72 heures affiche. La durée d'injection est le volume divisé par le débit : 10 secondes pour la perfusion. Le principe ALADA du CIRTACI demande la plus petite dose de qualité diagnostique. Un levier existe : la basse tension, de 80 à 100 kilovolts, rapproche l'énergie moyenne du seuil K de l'iode et permet de réduire la dose. Les études publiées concernent l'abdomen et le foie : l'appliquer au cerveau reste une extrapolation, et l'application ne l'affiche qu'à titre de conseil.",
    });
    stat(s, { x: M, y: 1.7, w: 3.8, big: "45,5 g", label: "Iode sur la séance" });
    stat(s, { x: M + 4.17, y: 1.7, w: 3.8, big: "10 s", label: "Injection de perfusion" });
    card(s, { x: M + 8.33, y: 1.7, w: 3.8, h: 2.6, fill: C.accent4, transparency: 88, name: "basse-tension" });
    txt(s, "80–100 kV", { x: M + 8.5, y: 1.95, w: 3.5, h: 1.1, fontSize: 40, bold: true, color: C.accent4, align: "center", valign: "middle" });
    txt(s, "À valider en neuro", { x: M + 8.5, y: 3.35, w: 3.5, h: 0.8, align: "center" });
    card(s, { x: M, y: 4.8, w: CW, h: 1.0, fill: C.accent1, transparency: 85, name: "alada" });
    txt(s, "ALADA : la plus petite dose diagnostique", { x: M + 0.3, y: 4.8, w: CW - 0.6, h: 1.0, valign: "middle", bold: true, color: C.text2, fontSize: 22 });
  }

  // 11 — État de l'art (matrice)
  pres.addSection({ title: S.art });
  {
    const s = content({
      section: S.art, title: "Aucun outil recensé ne couvre tout le parcours", cap: 35, // table
      keys: ["VENDOR-GUERBET-CC", "VENDOR-BAYER-P3T", "CONTRAST-RISK-2022", "KR-EALERT-2023", "CIRTACI-REIN-2.4"],
      extra: "? : non documenté dans les sources consultées",
      notes: "L'état de l'art se répartit en trois familles. Les logiciels des fabricants d'injecteurs : Contrast and Care de Guerbet collecte les données d'injection, alerte sur un débit de filtration bas et trace les lots ; Certegra P3T de Bayer personnalise le dosage, mais pas en neuro. Ils sont liés au matériel du fabricant. Les alertes dans le dossier informatisé : l'essai Contrast RISK en cardiologie interventionnelle, et l'alerte coréenne en scanner ambulatoire, qui a amélioré la détection sans changer le pronostic. Enfin les recommandations et calculateurs, hors du flux de travail. Un point d'interrogation signifie non documenté dans nos sources, pas absent. Aucun outil recensé ne réunit ces six fonctions : c'est la place de notre application.",
    });
    const Y = { text: "✔", options: { color: HEX.accent5, bold: true, align: "center" } };
    const N = { text: "✘", options: { color: HEX.accent2, bold: true, align: "center" } };
    const Q = { text: "?", options: { color: HEX.accent6, bold: true, align: "center" } };
    const P = { text: "partiel", options: { color: HEX.accent3, bold: true, align: "center" } };
    table(s, [
      [th(""), th("Fabricants", { align: "center" }), th("Alertes DPI", { align: "center" }), th("Guides", { align: "center" }), th("INES", { align: "center", fill: { color: HEX.accent1 } })],
      ["Protocoles neuro", Q, N, N, Y],
      ["Règles CIRTACI", Q, N, N, Y],
      ["IRA en cours", Q, Q, N, Y],
      ["Suivi après examen", Q, Y, N, Y],
      ["Traçabilité du lot", Y, N, N, Y],
      ["Sans matériel imposé", N, N, P, Y],
    ], { x: M, y: 1.6, w: CW, colW: [4.13, 2.0, 2.0, 2.0, 2.0], rowH: 0.68, fontSize: 20 });
  }

  // 12 — Architecture
  pres.addSection({ title: S.app });
  {
    const s = content({
      section: S.app, title: "Trois couches, des règles hors du code", keys: ["PROJET"], extra: "Dépôt du projet (app/) · HL7 FHIR R4",
      notes: "L'application est écrite en C++20 avec Qt 6. Elle se lit en trois couches. En haut, l'interface suit les cinq étapes du parcours : patient, produit, protocole, vérification et traçabilité. Au milieu, le cœur métier : le moteur de 44 règles, dont les textes, niveaux et sources sont dans des fichiers JSON séparés du code, le module rénal qui calcule le débit de filtration, détecte une insuffisance rénale aiguë et construit le plan de prévention, et les calculs de dose. En bas, la base SQLite avec un journal d'audit chaîné par empreintes SHA-256, et les exports normalisés : FHIR R4 et fiche de pharmacovigilance. Le principe reste le même partout : l'application informe, calcule et signale ; le clinicien décide.",
    });
    const layers = [
      ["Interface", ["Patient", "Produit", "Protocole", "Vérification", "Traçabilité"], C.accent1],
      ["Cœur métier", ["44 règles (JSON)", "Module rénal", "Calculs"], C.text2],
      ["Données", ["SQLite + audit", "FHIR R4", "CNPV"], C.accent6],
    ];
    layers.forEach(([name, boxes, col], i) => {
      const y = 1.6 + i * 1.7;
      card(s, { x: M, y, w: CW, h: 1.45, fill: col, transparency: 88, name: `couche-${i}` });
      s.addText(name, { x: M + 0.25, y, w: 2.3, h: 1.45, fontSize: 22, bold: true, color: col, valign: "middle", margin: 0, isTextBox: true });
      const bw = (CW - 2.8 - 0.2 * boxes.length) / boxes.length;
      boxes.forEach((b, j) => {
        const x = M + 2.7 + j * (bw + 0.2);
        s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x, y: y + 0.27, w: bw, h: 0.9, rectRadius: 0.06, fill: { color: C.background1 }, line: { color: col, width: 1 } });
        s.addText(b, { x, y: y + 0.27, w: bw, h: 0.9, fontSize: 18, color: C.text1, align: "center", valign: "middle", margin: 0.04, isTextBox: true });
      });
    });
  }

  // 13 — Étape Patient
  {
    const s = content({
      section: S.app, title: "Patient : IRA en cours détectée", keys: ["KDIGO-KHWAJA-2012", "CHEN-KGFR-2013", "CIRTACI-REIN-2.4"], extra: "Capture, cas synthétique N3",
      notes: "Voici l'étape Patient sur le cas N3, un patient hospitalisé dont la créatinine passe de 80 à 140 micromoles par litre en 36 heures. L'application lit l'historique, reconnaît une insuffisance rénale aiguë de stade 1 selon KDIGO, et l'écrit en rouge : le débit de filtration estimé n'est pas fiable, car la créatinine n'est pas stable. Elle affiche à titre d'information un débit cinétique selon Chen, avec son hypothèse de calcul. En dessous, le profil de risque sépare les facteurs reconnus par le CIRTACI des éléments évalués mais non indépendants, en grisé. Chaque ligne a un bouton Pourquoi, qui ouvre la source exacte. Ce n'est pas un score : nous avons refusé d'en inventer un.",
    });
    await shot(s, "N3_1_patient_dfg.png", [62, 262, 1441, 350], { x: M, y: 1.5, w: CW, h: 0.85, alt: "Bandeau DFGe du cas N3 : IRA en cours, DFGe non fiable, DFG cinétique" });
    s.addText("Facteurs reconnus ; autres grisés", { x: M, y: 2.55, w: 5.4, h: 0.45, fontSize: 18, bold: true, color: C.text2, margin: 0, isTextBox: true });
    await shot(s, "N3_1_patient_profil_renal.png", [51, 237, 791, 712], { x: M, y: 3.05, w: 5.4, h: 3.7, alt: "Profil de risque rénal du cas N3" });
    s.addText("« Pourquoi ? » : la source de la règle", { x: 6.3, y: 2.55, w: 6.43, h: 0.45, fontSize: 18, bold: true, color: C.text2, margin: 0, isTextBox: true });
    await shot(s, "N3_pourquoi_R-REN-12.png", [0, 70, 960, 480], { x: 6.3, y: 3.05, w: 6.43, h: 3.7, alt: "Fenêtre de provenance de la règle R-REN-12" });
  }

  // 14 — Vérification
  {
    const s = content({
      section: S.app, title: "Trois niveaux d'alerte, dérogation motivée", keys: ["LERONDEAU-2016", "CIRTACI-REIN-2.4", "DECRET-93-1155"], extra: "Captures, cas synthétiques Q8 et N2",
      notes: "L'étape Vérification classe chaque alerte en trois niveaux : bloquante en rouge, avertissement en orange, information en bleu. En haut, le cas Q8 : un patient allergique à l'Omnipaque, à qui l'on propose du Mediscan. Les deux sont de l'iohexol, la même molécule : l'application bloque, et une prémédication ne lève pas ce blocage. En bas, le cas N2 : un Code AVC chez un patient insuffisant rénal chronique. Les deux avertissements sont maintenus, chacun avec l'identité du médecin et un motif écrit, ce qu'exige le code de déontologie. L'examen peut alors être signé. L'application n'empêche pas de soigner : elle oblige seulement à tracer la décision.",
    });
    s.addText("Bloquante : même molécule", { x: M, y: 1.45, w: CW, h: 0.45, fontSize: 18, bold: true, color: C.accent2, margin: 0, isTextBox: true });
    await shot(s, "Q8_4_verification.png", [34, 260, 2196, 590], { x: M, y: 1.92, w: CW, h: 1.85, alt: "Alerte bloquante R-ALL-01, cas Q8" });
    s.addText("Avertissements maintenus avec motif", { x: M, y: 3.95, w: CW, h: 0.45, fontSize: 18, bold: true, color: C.accent3, margin: 0, isTextBox: true });
    await shot(s, "N2_4_verification_derogation.png", [34, 410, 2196, 745], { x: M, y: 4.4, w: CW, h: 2.45, alt: "Avertissements R-REN-02 et R-REN-03 maintenus avec motif, cas N2" });
  }

  // 15 — Apports
  {
    const s = content({
      section: S.app, title: "Six apports, avant et après l'examen", keys: ["KDIGO-KHWAJA-2012", "CHEN-KGFR-2013", "ACR-NKF-2020", "CIRTACI-REIN-2.4", "LOWKV-2011"],
      notes: "Voici nos six apports. Un : détecter une insuffisance rénale aiguë en cours à partir de l'historique, avec le débit cinétique en information. Deux : une boucle de suivi, où la créatinine de contrôle à 48 ou 72 heures est saisie et comparée ; si elle monte, l'application parle d'IRA associée au contraste, causalité non établie. Trois : la voie rapide Code AVC, qui n'ajoute aucun champ obligatoire. Quatre : le cumul d'iode sur 72 heures. Cinq : un conseil de basse tension, seulement informatif, dont l'affichage et l'acceptation sont tracés, et qui ne modifie jamais le protocole. Six : la source de chaque règle. S'y ajoute la traçabilité : lot, volume réel, rapport PDF, plan FHIR et brouillon de déclaration.",
    });
    ["IRA en cours", "Suivi à 48–72 h", "Voie rapide AVC", "Cumul d'iode 72 h", "Conseil basse tension", "Source de chaque règle"].forEach((h, i) => {
      const x = M + (i % 3) * 4.17, y = 1.7 + Math.floor(i / 3) * 2.45;
      card(s, { x, y, w: 3.8, h: 2.1, name: `apport-${i}` });
      badge(s, x + 0.3, y + 0.3, i + 1, C.accent1, 0.6);
      txt(s, h, { x: x + 0.3, y: y + 1.05, w: 3.2, h: 0.9, bold: true, color: C.text2, fontSize: 24 });
    });
  }

  // 16 — Validation
  {
    const s = content({
      section: S.app, title: "19 cas tests, 0 contre-indication manquée", keys: ["PROJET"], extra: "docs/VALIDATION_REPORT.md · détail par cas en annexe",
      notes: "Nous avons testé l'application sur 19 vignettes : les dix cas du quiz, plus une variante, et huit cas de neuro-imagerie. Chaque cas est un fichier, rejoué automatiquement à chaque compilation. Le critère reprend la notation asymétrique du quiz, où manquer une contre-indication coûte deux points. Résultat : 19 verdicts sur 19 identiques à l'attendu, et aucune contre-indication manquée. Le détail par cas est en annexe. Il faut être honnête sur la portée de ce chiffre. Les cas, les réponses attendues et le code ont été écrits par la même équipe : c'est une vérification de cohérence interne, pas une validation clinique. La prochaine étape est une relecture des réponses attendues par des cliniciens.",
    });
    stat(s, { x: M, y: 1.7, w: 5.9, big: "19/19", label: "Verdicts conformes" });
    stat(s, { x: M + 6.23, y: 1.7, w: 5.9, big: "0", label: "Contre-indication manquée", color: C.accent5 });
    card(s, { x: M, y: 4.8, w: CW, h: 1.0, fill: C.accent3, transparency: 88, name: "limite" });
    txt(s, "Cohérence interne, pas validation clinique", { x: M + 0.3, y: 4.8, w: CW - 0.6, h: 1.0, valign: "middle", bold: true, color: C.accent3, fontSize: 22 });
  }

  // 17 — Réponse au cas
  {
    const s = content({
      section: S.app, title: "Cas Mongi : possible, avec précautions", keys: ["CIRTACI-REIN-2.4"], extra: "Captures, cas synthétique Q4",
      notes: "Revenons au cas du début, Monsieur Mongi. La réponse est : injection possible, avec précautions. À gauche, le profil de risque : le seul vrai facteur est l'insuffisance rénale chronique, avec un débit sous 30 en voie veineuse ; le diabète, l'hypertension et la metformine sont en grisé, non indépendants. À droite, deux avertissements : risque d'IRA post-contraste avec hydratation, et arrêt de la metformine pendant 48 heures. En bas, le plan : hydratation intraveineuse de 7 à 15 millilitres par kilo, soit 574 à 1 230 millilitres pour 82 kilos, arrêt de la metformine, et créatinine de contrôle à 48 ou 72 heures. La décision reste au médecin, qui maintient ou modifie, motive, puis signe.",
    });
    s.addText("Seul facteur : IRC", { x: M, y: 1.45, w: 5.2, h: 0.45, fontSize: 18, bold: true, color: C.text2, margin: 0, isTextBox: true });
    await shot(s, "Q4_1_patient_profil_renal.png", [51, 237, 791, 712], { x: M, y: 1.95, w: 5.2, h: 3.6, alt: "Cas Q4 : profil de risque" });
    s.addText("Deux avertissements à motiver", { x: 6.0, y: 1.45, w: 6.73, h: 0.45, fontSize: 18, bold: true, color: C.accent3, margin: 0, isTextBox: true });
    await shot(s, "Q4_4_verification.png", [40, 425, 1130, 735], { x: 6.0, y: 1.95, w: 6.73, h: 3.6, alt: "Cas Q4 : avertissements R-REN-03 et R-MED-01" });
    card(s, { x: M, y: 5.8, w: CW, h: 0.9, fill: C.text2, name: "reponse" });
    s.addText("Hydratation IV · arrêt metformine 48 h · créatinine à 48–72 h", { x: M + 0.25, y: 5.8, w: CW - 0.5, h: 0.9, fontSize: 22, bold: true, color: C.background1, valign: "middle", margin: 0, isTextBox: true });
  }

  // 18 — Perspectives + conclusion
  pres.addSection({ title: S.persp });
  {
    const s = content({
      section: S.persp, title: "Perspectives et conclusion", keys: ["PCT-ANMPS"],
      notes: "Pour la suite, quatre chantiers principaux. Exprimer les règles en langage standard, CQL et FHIR Clinical Reasoning, pour qu'elles soient partagées et relues. Recevoir la créatinine directement du laboratoire par message HL7, sans ressaisie. Évaluer l'outil de façon prospective au service, avec une étude d'utilisabilité auprès des médecins et des manipulateurs. Et le faire évaluer par l'ANMPS avant tout usage clinique. D'autres pistes, comme la cystatine C, attendront des données réelles et un accord éthique. Pour conclure, trois messages. Le risque rénal se gère par des règles simples et sourcées. Détecter et suivre comptent autant que prévenir. Et l'outil informe, mais c'est le clinicien qui décide.",
    });
    txt(s, ["Règles CQL / FHIR", "Créatinine du labo", "Étude prospective", "Évaluation ANMPS"].map((t, i, a) => ({ text: t, options: { bullet: true, breakLine: i < a.length - 1 } })),
      { x: M, y: 1.75, w: 5.8, h: 4.6, fontSize: 24, paraSpaceAfter: 14 });
    ["Règles simples et sourcées", "Détecter et suivre", "Le clinicien décide"].forEach((m, i) => {
      const y = 1.6 + i * 1.65;
      card(s, { x: 6.8, y, w: 5.93, h: 1.45, fill: C.text2, name: `message-${i}` });
      badge(s, 7.05, y + 0.45, i + 1, C.accent1);
      txt(s, m, { x: 7.8, y: y + 0.1, w: 4.8, h: 1.25, valign: "middle", bold: true, color: C.background1, fontSize: 24 });
    });
  }

  // 19 — Questions
  {
    close();
    slideNo += 1;
    const s = track(pres.addSlide({ masterName: "TITRE", sectionTitle: S.persp }), slideNo, 15);
    s.addText("Merci. Questions ?", { placeholder: "title" });
    s.addText("Annexes et références à la suite", { placeholder: "body" });
    const notes = "Merci de votre attention. Nous sommes prêts pour vos questions. En annexe se trouvent les éléments de détail que nous n'avons pas présentés : la liste des règles du volet rénal avec leurs sources, les équations implémentées, les fiches de protocole complètes, les résultats cas par cas de la validation, un glossaire, puis les références numérotées. Si une question porte sur une règle précise, nous pouvons aussi ouvrir l'application et afficher sa fenêtre Pourquoi, qui donne la source, la version et la date de dernière revue de la règle, ainsi que son niveau d'alerte.";
    s.addNotes(notes); checkNotes(slideNo, notes);
    pending = s;
  }

  // ---------- Annexes (backup: no word cap) ----------
  pres.addSection({ title: S.ann });
  const annex = (o) => content({ ...o, section: S.ann, cap: Infinity });

  // A — Règles du volet rénal
  {
    const rules = JSON.parse(fs.readFileSync(path.join(ROOT, "app/data/rules.json"), "utf8"));
    const pick = ["R-REN-03", "R-REN-04", "R-REN-09", "R-REN-11", "R-REN-12", "R-REN-13", "R-REN-14", "R-REN-15", "R-DEL-01", "R-DOS-01", "R-DOS-02", "R-ALL-03", "R-PRG-01"];
    const cond = {
      "R-REN-03": "IV / IA 2e passage, DFGe < 30 ou IRA, hors dialyse", "R-REN-04": "IA 1er passage, DFGe < 45 ou IRA",
      "R-REN-09": "Urgence vitale sans créatinine, néphropathie ou IRA connue", "R-REN-11": "Urgence vitale sans créatinine ni néphropathie",
      "R-REN-12": "Historique : +26,5 µmol/L en 48 h ou ×1,5 en 7 j", "R-REN-13": "Réanimation, DFGe 30–44",
      "R-REN-14": "Patient à risque ou urgence sans créatinine", "R-REN-15": "Contrôle 48–72 h : +26,5 µmol/L ou ×1,5",
      "R-DEL-01": "Injection < 4 h (ou < 48 h si DFGe < 30 / dialyse)", "R-DOS-01": "Injection iodée dans les 72 h",
      "R-DOS-02": "IV, DFGe < 30 ou IRA, hors dialyse", "R-ALL-03": "Allergie déclarée aux fruits de mer / « à l'iode »",
      "R-PRG-01": "Grossesse",
    };
    const lvl = { BLOQUANTE: ["Bloquante", HEX.accent2], AVERTISSEMENT: ["Avertissement", HEX.accent3], INFORMATION: ["Information", HEX.accent4] };
    const rows = pick.map((code) => {
      const r = rules.find((x) => x.code === code);
      cite([r.source_key]);
      return [{ text: code, options: { bold: true } }, { text: lvl[r.niveau][0], options: { color: lvl[r.niveau][1], bold: true } }, cond[code], `[${citeOrder.indexOf(r.source_key) + 1}]`];
    });
    for (const [part, chunk] of [[1, rows.slice(0, 7)], [2, rows.slice(7)]]) {
      const s = annex({
        title: `Annexe A — Règles du volet rénal (${part}/2)`, extra: "app/data/rules.json · 44 règles : CANONICAL_SPEC.md",
        notes: "Cette annexe liste les règles du volet rénal, avec leur niveau, leur condition de déclenchement et le numéro de leur source dans la liste des références. Les règles R-REN-11 à 15, R-DOS-01 et 02, R-ALL-03 et R-PRG-01 ont été ajoutées pendant ce projet ; R-REN-09 et R-DEL-01 ont été révisées en version 2. Aucune règle rénale n'est bloquante : conformément au CIRTACI et au consensus ACR et NKF, l'insuffisance rénale n'est pas une contre-indication formelle à l'injection. La liste complète des 44 règles, avec leur politique de dérogation, figure dans la spécification canonique du dépôt. Chaque règle porte une version et une date de dernière revue.",
      });
      table(s, [[th("Règle"), th("Niveau"), th("Condition"), th("Source")], ...chunk], { x: M, y: 1.5, w: CW, colW: [1.8, 2.1, 6.93, 1.3], rowH: 0.66, fontSize: 16 });
    }
  }

  // B — Équations
  {
    const s = annex({
      title: "Annexe B — Équations implémentées", keys: ["CKD-EPI-2021", "SCHWARTZ-2009", "KDIGO-KHWAJA-2012", "CHEN-KGFR-2013", "CHEN-2019"],
      notes: "Voici les équations codées dans l'application. CKD-EPI 2021 sans coefficient racial chez l'adulte, avec la créatinine en milligrammes par décilitre. Schwartz révisée 2009 chez l'enfant, qui exige la taille. Les critères et stades KDIGO pour détecter une insuffisance rénale aiguë sur l'historique. Et le débit cinétique de Chen, dans la forme reprise par Chen et Chiaramonte en 2019, équation 8, qui suppose une hausse maximale journalière de la créatinine ; par défaut nous l'estimons avec un volume de distribution de 0,5 litre par kilo, et cette hypothèse est affichée. Chaque équation est couverte par des tests unitaires, avec des valeurs calculées à la main.",
    });
    const eq = [
      ["CKD-EPI 2021", "142 × min(Scr/κ, 1)^α × max(Scr/κ, 1)^−1,200 × 0,9938^âge × 1,012 [F]\nκ = 0,7 (F) / 0,9 (H) ; α = −0,241 (F) / −0,302 (H) ; Scr en mg/dL"],
      ["Schwartz 2009", "DFGe = 0,413 × taille (cm) / Scr (mg/dL)"],
      ["KDIGO", "IRA si +26,5 µmol/L en 48 h ou ×1,5 la base en 7 j\nStades : 1 = ×1,5–1,9 ; 2 = ×2,0–2,9 ; 3 = ×3, ≥ 353,6 µmol/L ou dialyse"],
      ["DFG cinétique", "KeGFR = (SScr × eGFRss / Cr moyenne) × (1 − ΔCr / (ΔCrmax/j × Δt))"],
    ];
    eq.forEach(([h, b], i) => {
      const y = 1.5 + i * 1.32;
      card(s, { x: M, y, w: CW, h: 1.18, name: `equation-${i}` });
      s.addText(h, { x: M + 0.2, y, w: 2.6, h: 1.18, fontSize: 18, bold: true, color: C.text2, valign: "middle", margin: 0, isTextBox: true });
      s.addText(b, { x: M + 2.9, y, w: CW - 3.1, h: 1.18, fontSize: 16, color: C.text1, valign: "middle", margin: 0, isTextBox: true });
    });
  }

  // C — Fiches de protocole
  {
    const s = annex({
      title: "Annexe C — Fiches de protocole 17–21", keys: ["DKHIL-2026", "NEURO-FICHES", "PROJET"], extra: "* débit de la fiche 17 : choix du projet",
      notes: "Cette annexe détaille les fiches de neuro-imagerie 17 à 21 utilisées comme protocoles secondaires, à côté des deux protocoles du Code AVC. Le scanner cérébral de la fiche 17 utilise un cathéter 20 G ; son débit n'est pas chiffré dans la fiche, et la plage de 2 à 3 millilitres par seconde est un choix du projet, signalé par un astérisque. Les angioscanners artériel et veineux des fiches 18 et 19 utilisent 60 à 80 millilitres à 3 à 4 millilitres par seconde, avec un déclenchement sur seuil de densité. La fiche 21 décrit l'angioscanner de mort encéphalique à 2 millilitres par kilo, avec ses critères cliniques préalables, que l'application vérifie avant validation.",
    });
    table(s, [
      [th("Examen"), th("Volume"), th("Débit"), th("Cathéter"), th("Acquisition")],
      [{ text: "Angioscanner TSA", options: { bold: true } }, "80 mL (60–80)", "3 mL/s (3–4)", "18 G", "Bolus tracking"],
      [{ text: "Perfusion (CTP)", options: { bold: true } }, "50 mL (35–50)", "5 mL/s (5–10)", "16 G", "40 s (fiche 20)"],
      ["F17 Scanner cérébral", "50–80 mL", "2–3 mL/s*", "20 G", "Spirale répétée"],
      ["F18 Angio artériel", "60–80 mL", "3–4 mL/s", "18 G", "C5, 140 UH"],
      ["F19 Angio veineux", "60–80 mL", "3–4 mL/s", "18 G", "C2, 120 UH"],
      ["F21 Mort encéphalique", "2 mL/kg", "3 mL/s", "18 G", "≥ 3 hélices"],
    ], { x: M, y: 1.5, w: CW, colW: [3.3, 2.2, 2.2, 1.6, 2.83], rowH: 0.62, fontSize: 16 });
  }

  // D — Résultats par cas
  {
    const s = annex({
      title: "Annexe D — Validation, résultats par cas", keys: ["PROJET"], extra: "app/tests/vignettes · docs/VALIDATION_REPORT.md",
      notes: "Cette annexe donne le résultat cas par cas des 19 vignettes : les dix cas du quiz, une variante du cas 8, et huit cas de neuro-imagerie synthétiques. Pour chaque cas, le verdict attendu est fixé dans le fichier du cas, puis comparé au verdict obtenu par le moteur. Les trois verdicts possibles sont : injection possible, possible avec précautions, ou contre-indiquée. Tous concordent. Le rapport de validation du dépôt détaille les observations, par exemple les règles supplémentaires déclenchées sans changer le verdict. Rappel : il s'agit d'une vérification de cohérence interne, pas d'une validation clinique.",
    });
    const res = fs.readFileSync(path.join(ROOT, "app/build/vignette_results.md"), "utf8").split("\n")
      .filter((l) => /^\| [QN]\d/.test(l)).map((l) => l.split("|").map((c) => c.trim()));
    const label = { POSSIBLE: ["Possible", HEX.accent5], PRECAUTIONS: ["Précautions", HEX.accent3], CONTRE_INDIQUE: ["Contre-indiqué", HEX.accent2] };
    const v = (k) => ({ text: label[k][0], options: { color: label[k][1], bold: true } });
    const rows = res.map((r) => [r[1], v(r[2]), v(r[3])]);
    const hdr = [th("Cas"), th("Attendu"), th("Obtenu")];
    table(s, [hdr, ...rows.slice(0, 10)], { x: M, y: 1.5, w: 5.9, colW: [1.1, 2.4, 2.4], rowH: 0.45, fontSize: 14 });
    table(s, [hdr, ...rows.slice(10)], { x: M + 6.23, y: 1.5, w: 5.9, colW: [1.1, 2.4, 2.4], rowH: 0.45, fontSize: 14 });
  }

  // E — Glossaire
  {
    const s = annex({
      title: "Annexe E — Glossaire",
      notes: "Ce glossaire reprend les abréviations utilisées dans la présentation. Nous avons gardé les termes français du CIRTACI quand ils existent, comme IRA post-contraste ou DFGe, et les sigles anglais quand ils sont consacrés, comme CA-AKI et CI-AKI du consensus ACR et NKF, ou FHIR pour l'interopérabilité. Le principe ALADA signifie utiliser la dose la plus faible qui permet un diagnostic. La CNPV désigne le Centre national de pharmacovigilance en Tunisie, et l'ANMPS l'Agence nationale du médicament et des produits de santé. Les unités Hounsfield mesurent la densité au scanner, et donc le rehaussement apporté par l'iode.",
    });
    const g = [
      ["PCI", "Produit de contraste iodé"], ["IRA-PC", "IRA post-contraste (PC-AKI)"], ["CA-AKI", "IRA associée au contraste"],
      ["CI-AKI", "IRA induite par le contraste"], ["DFGe", "Débit de filtration glomérulaire estimé"], ["KDIGO", "Kidney Disease: Improving Global Outcomes"],
      ["CTP", "Scanner de perfusion cérébrale"], ["TSA", "Troncs supra-aortiques"], ["ALADA", "As Low As Diagnostically Acceptable"],
      ["UH", "Unités Hounsfield"], ["CNPV", "Centre national de pharmacovigilance"], ["ANMPS", "Agence nationale du médicament"],
      ["FHIR", "Standard HL7 d'échange de données"], ["DPI", "Dossier patient informatisé"],
    ];
    const half = Math.ceil(g.length / 2);
    [g.slice(0, half), g.slice(half)].forEach((col, ci) => {
      table(s, col.map(([a, b]) => [{ text: a, options: { bold: true, color: HEX.dk2 } }, b]), { x: M + ci * 6.15, y: 1.5, w: 5.95, colW: [1.6, 4.35], rowH: 0.62, fontSize: 16 });
    });
  }

  // Références (numbered, in order of first citation)
  close();
  pres.addSection({ title: "Références" });
  const per = 7;
  for (let p = 0; p * per < citeOrder.length; p++) {
    slideNo += 1;
    const s = pres.addSlide({ masterName: "CONTENU", sectionTitle: "Références" });
    s.addText(`Références (${p + 1}/${Math.ceil(citeOrder.length / per)})`, { placeholder: "title" });
    s.addText("Style Vancouver · toutes vérifiées (PubMed, PDF du dépôt ou documentation primaire)", { placeholder: "source" });
    const chunk = citeOrder.slice(p * per, (p + 1) * per);
    s.addText(chunk.map((k, i) => ({
      text: `${p * per + i + 1}. ${REFS[k].citation_vancouver}${REFS[k].doi ? " doi:" + REFS[k].doi : ""}`,
      options: { breakLine: i < chunk.length - 1 },
    })), { x: M, y: 1.4, w: CW, h: 5.4, fontSize: 14, color: C.text1, valign: "top", paraSpaceAfter: 6, margin: 0, isTextBox: true });
    const notes = "Les références sont numérotées dans l'ordre de leur première citation, et listées en style Vancouver. Chacune a été vérifiée : soit dans PubMed avec son identifiant et son DOI, soit dans le PDF présent dans le dépôt du projet, soit dans la documentation primaire du fabricant pour les logiciels commerciaux. Les références que nous n'avons pas pu vérifier, comme la fiche allergie du CIRTACI dans sa version exacte, le texte précis des recommandations américaines 2026 sur l'AVC, ou le numéro de la loi relative à la pharmacovigilance, n'apparaissent pas sur les diapositives. Elles sont listées, avec ce qui reste à confirmer, dans le fichier des questions ouvertes.";
    s.addNotes(notes); checkNotes(slideNo, notes);
  }

  if (errors.length) throw new Error("QA failed:\n  " + errors.join("\n  "));
  await pres.writeFile({ fileName: OUT });
  const { applyTheme } = require("./tools/apply_theme.js");
  await applyTheme(OUT, THEME);
  console.log(`wrote ${OUT} (${slideNo} slides, 18 main, ${citeOrder.length} references)`);
}

build().catch((e) => { console.error(e.message || e); process.exit(1); });
