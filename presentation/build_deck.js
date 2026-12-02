// Builds presentation/Presentation_PCI_IRA.pptx from code (pptxgenjs).
// Run from presentation/:  npm install && node build_deck.js
// Rules enforced here: every source key must exist and be verified in app/data/references.json;
// body text <= ~40 words per slide (warned); notes 80–150 words (warned); tables >= 14 pt, body >= 18 pt.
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
    { placeholder: { options: { name: "kicker", type: "body", x: M, y: 0.28, w: CW, h: 0.35, fontSize: 14, bold: true, color: C.accent1, margin: 0 }, text: "" } },
    { placeholder: { options: { name: "title", type: "title", x: M, y: 0.62, w: CW, h: 0.8, fontSize: 32, bold: true, color: C.text2, align: "left", valign: "top", margin: 0 }, text: "" } },
    { placeholder: { options: { name: "source", type: "body", x: M, y: 6.98, w: 11.2, h: 0.32, fontSize: 11, color: C.accent6, valign: "middle", margin: 0 }, text: "" } },
  ],
  slideNumber: { x: 12.25, y: 6.98, w: 0.5, h: 0.32, fontSize: 11, color: HEX.accent6, align: "right" },
});

// ---------- helpers ----------
const usedRefs = new Set();
let bodyWords = 0;
const warnings = [];
const words = (s) => (s.match(/[\p{L}\p{N}]+/gu) || []).length;
let slideNo = 0;
let current = null;

function src(...keys) {
  for (const k of keys) {
    const r = REFS[k];
    if (!r) throw new Error(`unknown source key ${k}`);
    if (!r.verified) throw new Error(`unverified source ${k} cannot go on a slide`);
    usedRefs.add(k);
  }
}

function finish() {
  if (!current) return;
  if (current.countBody && bodyWords > 45) warnings.push(`slide ${slideNo}: ${bodyWords} body words`);
  const n = words(current.notes);
  if (n < 80 || n > 150) warnings.push(`slide ${slideNo}: notes ${n} words`);
}

function content({ section, kicker, title, source, keys = [], notes, countBody = true }) {
  finish();
  slideNo += 1;
  bodyWords = 0;
  src(...keys);
  const s = pres.addSlide({ masterName: "CONTENU", sectionTitle: section });
  s.addText(kicker, { placeholder: "kicker" });
  s.addText(title, { placeholder: "title" });
  if (source) s.addText(source, { placeholder: "source" });
  s.addNotes(notes);
  current = { notes, countBody };
  return s;
}

// Body text (>= 18 pt). Counts words.
function txt(s, text, opts) {
  const runs = Array.isArray(text) ? text : [{ text }];
  for (const r of runs) bodyWords += words(r.text);
  s.addText(runs, { fontSize: 18, color: C.text1, valign: "top", margin: 0.05, isTextBox: true, ...opts });
}

function card(s, { x, y, w, h, fill = C.background2, transparency = 0, name }) {
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, {
    x, y, w, h, rectRadius: 0.08, fill: { color: fill, transparency }, line: { color: fill, transparency }, objectName: name,
  });
}

// Numbered circle: the deck's visual motif.
function badge(s, x, y, label, color = C.accent1, d = 0.5) {
  s.addShape(pres.shapes.OVAL, { x, y, w: d, h: d, fill: { color }, line: { color } });
  s.addText(String(label), { x, y, w: d, h: d, fontSize: 16, bold: true, color: C.background1, align: "center", valign: "middle", margin: 0, isTextBox: true });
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
  return { w: iw, h: ih };
}

function table(s, rows, opts) {
  s.addTable(rows, { fontSize: 14, color: HEX.dk1, border: { type: "solid", pt: 0.75, color: "CBD5E1" }, valign: "middle", margin: 0.06, ...opts });
}
const th = (t, extra = {}) => ({ text: t, options: { bold: true, color: HEX.lt1, fill: { color: HEX.dk2 }, ...extra } });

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
    const s = pres.addSlide({ masterName: "TITRE", sectionTitle: S.open });
    s.addText("Produits de contraste iodés en scanner cérébral", { placeholder: "title" });
    s.addText("Du risque d'IRA post-contraste à une aide à la décision traçable", { placeholder: "body" });
    s.addText("Équipe projet INES · Encadrement : Dr DKHIL · Décembre 2026", {
      x: M, y: 6.3, w: 7.4, h: 0.4, fontSize: 16, color: C.background2, margin: 0, isTextBox: true });
    const plan = ["Contexte et problématique", "Généralités", "État de l'art", "Conception de l'application", "Perspectives"];
    s.addText("Plan", { x: 8.7, y: 1.2, w: 4, h: 0.5, fontSize: 22, bold: true, color: C.background1, margin: 0, isTextBox: true });
    plan.forEach((p, i) => {
      const y = 1.9 + i * 0.85;
      s.addShape(pres.shapes.OVAL, { x: 8.7, y, w: 0.55, h: 0.55, fill: { color: C.accent1 }, line: { color: C.accent1 } });
      s.addText(String(i + 1), { x: 8.7, y, w: 0.55, h: 0.55, fontSize: 18, bold: true, color: C.background1, align: "center", valign: "middle", margin: 0, isTextBox: true });
      s.addText(p, { x: 9.45, y, w: 3.5, h: 0.55, fontSize: 18, color: C.background1, valign: "middle", margin: 0, isTextBox: true });
    });
    s.addNotes("Bonjour. Notre projet porte sur la gestion des produits de contraste iodés en scanner cérébral, avec un fil conducteur précis : l'insuffisance rénale aiguë post-contraste. Nous allons suivre le plan demandé. D'abord le contexte et la problématique, puis les généralités sur les produits iodés et sur l'insuffisance rénale aiguë, ensuite un état de l'art des outils existants, la conception de notre application, et enfin les perspectives. Toutes les captures d'écran de la présentation viennent de l'application elle-même, sur des patients synthétiques : aucune donnée réelle n'est utilisée. Chaque règle clinique affichée est reliée à sa source, que nous citons en bas de chaque diapositive.");
    current = { notes: "x ".repeat(100), countBody: false };
  }

  // 2 — Contexte
  pres.addSection({ title: S.ctx });
  {
    const s = content({
      section: S.ctx, kicker: S.ctx, title: "Urgence AVC : l'injection est sur le chemin critique",
      source: "Dr DKHIL 2026 ; fiches neuro 18–20 ; SFR-CIRTACI V2.4 (2020)", keys: ["DKHIL-2026", "NEURO-FICHES", "CIRTACI-REIN-2.4"],
      notes: "En neuro-imagerie d'urgence, l'alerte AVC déclenche une chaîne d'examens injectés : un angioscanner des troncs supra-aortiques, puis un scanner de perfusion cérébrale, avant la décision de thrombolyse ou de thrombectomie. Les deux injections se font en quelques minutes, par voie veineuse. Chaque minute de retard compte pour le patient, mais chaque injection comporte des risques. Nous en retenons quatre : l'insuffisance rénale aiguë post-contraste, les réactions d'hypersensibilité, les erreurs de protocole comme un débit incompatible avec le cathéter, et le manque de traçabilité du lot et du volume injecté. Le défi est donc de sécuriser sans ralentir.",
    });
    const steps = ["Alerte AVC", "Angioscanner TSA\n80 mL", "Scanner de perfusion\n50 mL", "Décision\nthrombolyse / thrombectomie"];
    steps.forEach((t, i) => {
      const x = M + i * 3.1;
      card(s, { x, y: 1.75, w: 2.7, h: 1.25, fill: i === 0 ? C.text2 : C.background2, name: `etape-${i}` });
      txt(s, t, { x: x + 0.1, y: 1.8, w: 2.5, h: 1.15, align: "center", valign: "middle", bold: i === 0, color: i === 0 ? C.background1 : C.text1 });
      if (i < 3) s.addShape(pres.shapes.RIGHT_ARROW, { x: x + 2.75, y: 2.2, w: 0.3, h: 0.35, fill: { color: C.accent1 }, line: { color: C.accent1 } });
    });
    const risks = [
      ["IRA post-contraste", C.accent2], ["Hypersensibilité", C.accent2],
      ["Erreur de protocole", C.accent3], ["Traçabilité manquante", C.accent4],
    ];
    txt(s, "Risques à maîtriser à chaque injection", { x: M, y: 3.45, w: CW, h: 0.45, bold: true, color: C.text2 });
    risks.forEach(([t, col], i) => {
      const x = M + i * 3.1;
      card(s, { x, y: 4.05, w: 2.7, h: 1.5, fill: col, transparency: 88, name: `risque-${i}` });
      badge(s, x + 0.2, 4.25, i + 1, col);
      txt(s, t, { x: x + 0.2, y: 4.85, w: 2.4, h: 0.6, bold: true, color: col });
    });
  }

  // 3 — Problématique
  {
    const s = content({
      section: S.ctx, kicker: S.ctx, title: "Comment sécuriser l'injection sans ralentir l'urgence ?",
      source: "Cahier des charges du projet ; quiz CONTRAST-QUEST (cas synthétique)", keys: ["PROJET"],
      notes: "Notre problématique tient en une question : comment sécuriser l'injection sans ralentir l'urgence ? Nous en tirons trois objectifs : évaluer le risque rénal avant l'examen, détecter une insuffisance rénale aiguë déjà en cours, et assurer le suivi après l'injection. Nos critères de réussite sont mesurables : aucune contre-indication manquée sur les cas tests, aucun champ obligatoire ajouté dans le parcours Code AVC, et chaque alerte reliée à sa source. Avant d'aller plus loin, voici un cas tiré du quiz du cours. Monsieur Mongi, cinquante ans, hypertendu, diabétique sous metformine, avec un débit de filtration estimé à 29, doit passer un scanner en urgence. Peut-on injecter ? Gardez votre réponse : l'application la donnera à la fin de la présentation.",
    });
    const objs = ["Évaluer le risque avant l'examen", "Détecter une IRA en cours", "Suivre la créatinine après"];
    txt(s, "Objectifs", { x: M, y: 1.7, w: 6, h: 0.45, bold: true, color: C.text2 });
    objs.forEach((o, i) => { badge(s, M, 2.35 + i * 0.85, i + 1); txt(s, o, { x: M + 0.7, y: 2.38 + i * 0.85, w: 5.4, h: 0.5 }); });
    txt(s, [{ text: "Critères : ", options: { bold: true } }, { text: "0 CI manquée · 0 champ ajouté en Code AVC · alertes sourcées" }],
      { x: M, y: 5.1, w: 6.1, h: 1.0, color: C.text2 });
    card(s, { x: 7.3, y: 1.7, w: 5.43, h: 4.6, fill: C.text2, name: "cas-quiz" });
    txt(s, "Cas du quiz", { x: 7.6, y: 1.9, w: 4.8, h: 0.45, bold: true, color: C.background1 });
    txt(s, "M. Mongi, 50 ans · HTA · diabète sous metformine · DFGe 29 · urgence", { x: 7.6, y: 2.5, w: 4.8, h: 1.4, fontSize: 22, color: C.background1 });
    txt(s, "Peut-on injecter ?", { x: 7.6, y: 4.1, w: 4.8, h: 0.6, fontSize: 26, bold: true, color: C.background1 });
    txt(s, "Réponse à la diapositive 19", { x: 7.6, y: 5.4, w: 4.8, h: 0.5, italic: true, color: C.background2 });
  }

  // 4 — Biophysique ICM
  pres.addSection({ title: S.gen });
  {
    const prods = JSON.parse(fs.readFileSync(path.join(ROOT, "app/data/products_tunisia.json"), "utf8"));
    const osm = (id) => prods.find((p) => p.id === id);
    const s = content({
      section: S.gen, kicker: S.gen, title: "L'iode rend le sang visible aux rayons X",
      source: "Constantes physiques de l'iode ; données produits du service (products_tunisia.json) ; SFR-CIRTACI V2.4", keys: ["CIRTACI-REIN-2.4"],
      notes: "Les produits de contraste iodés doivent leur effet à l'atome d'iode, de numéro atomique 53. Son seuil d'absorption K se situe à 33,2 kiloélectronvolts : quand l'énergie des photons se rapproche de ce seuil, l'effet photoélectrique augmente et l'atténuation aussi. Le sang chargé en iode apparaît alors plus dense, ce qui se mesure en unités Hounsfield. Les produits diffèrent par leur osmolalité. Les produits de haute osmolalité ne sont plus utilisés, comme le rappelle le CIRTACI, et l'application les bloque. Les produits de basse osmolalité et iso-osmolaires sont la norme. Les valeurs affichées viennent de la liste des produits du service. Nous y reviendrons avec le levier de la basse tension.",
    });
    const cols = [
      ["Atténuation", "Iode : Z = 53\nSeuil K : 33,2 keV\n→ effet photoélectrique\n→ rehaussement (UH)"],
      ["Osmolalité (mOsm/kg)", `Haute : ${osm("TELEBRIX_350").osmolalite_mosm_kg} (bloquée)\nBasse : ${osm("IOMERON_350").osmolalite_mosm_kg}–${osm("OMNIPAQUE_350").osmolalite_mosm_kg}\nIso : iodixanol`],
      ["En pratique", "Basse ou iso-osmolaires uniquement\n≥ 350 mg I/mL en neuro"],
    ];
    cols.forEach(([h, b], i) => {
      const x = M + i * 4.1;
      card(s, { x, y: 1.75, w: 3.8, h: 4.6, name: `col-${i}` });
      badge(s, x + 0.25, 1.95, i + 1);
      txt(s, h, { x: x + 0.25, y: 2.6, w: 3.4, h: 0.5, bold: true, color: C.text2, fontSize: 20 });
      txt(s, b, { x: x + 0.25, y: 3.2, w: 3.4, h: 2.9, paraSpaceAfter: 6 });
    });
  }

  // 5 — IRA : définition, terminologie, mécanismes
  {
    const s = content({
      section: S.gen, kicker: S.gen, title: "IRA post-contraste : définition, termes et mécanismes",
      source: "Khwaja 2012 (KDIGO) ; SFR-CIRTACI V2.4 §I–II ; Davenport 2020 (ACR–NKF)", keys: ["KDIGO-KHWAJA-2012", "CIRTACI-REIN-2.4", "ACR-NKF-2020"],
      notes: "L'insuffisance rénale aiguë post-contraste reprend la définition KDIGO 2012 : une hausse de la créatininémie d'au moins 26,5 micromoles par litre, ou d'au moins une fois et demie la valeur de base, dans les 48 à 72 heures après l'injection. KDIGO la gradue en trois stades selon l'ampleur de la hausse. Les termes comptent : IRA post-contraste est le terme général. Le consensus ACR et NKF distingue l'IRA associée au contraste, simplement coïncidente, de l'IRA réellement induite par le contraste, devenue rare. C'est pourquoi notre application écrit toujours causalité non établie. Côté mécanismes, le CIRTACI décrit une tubulopathie aiguë par mécanisme ischémique et par toxicité cellulaire directe.",
    });
    table(s, [
      [th("Stade KDIGO"), th("Créatinine")],
      ["1", "×1,5–1,9 ou +26,5 µmol/L en 48 h"],
      ["2", "×2,0–2,9"],
      ["3", "×3 ou ≥ 353,6 µmol/L ou dialyse"],
    ], { x: M, y: 1.75, w: 5.9, colW: [1.7, 4.2], rowH: 0.5 });
    txt(s, [
      { text: "IRA-PC", options: { bold: true } }, { text: " : terme général\n" },
      { text: "CA-AKI", options: { bold: true } }, { text: " : associée, coïncidente\n" },
      { text: "CI-AKI", options: { bold: true } }, { text: " : induite, devenue rare" },
    ], { x: M, y: 4.05, w: 5.9, h: 1.6, paraSpaceAfter: 6 });
    // Mechanism diagram (CIRTACI §I: ischaemic + direct cellular toxicity)
    const bx = 7.2;
    card(s, { x: bx + 1.35, y: 1.75, w: 2.8, h: 0.75, fill: C.text2, name: "pci-rein" });
    txt(s, "PCI dans le rein", { x: bx + 1.35, y: 1.75, w: 2.8, h: 0.75, align: "center", valign: "middle", bold: true, color: C.background1 });
    const arrow = (x, y, w, h, flipH) => s.addShape(pres.shapes.LINE, { x, y, w, h, flipH, line: { color: HEX.accent1, width: 2, endArrowType: "triangle" } });
    [["Mécanisme ischémique", 0], ["Toxicité cellulaire directe", 2.95]].forEach(([t, dx]) => {
      card(s, { x: bx + dx, y: 3.3, w: 2.6, h: 0.95, fill: C.accent1, transparency: 85, name: t });
      txt(s, t, { x: bx + dx + 0.1, y: 3.3, w: 2.4, h: 0.95, align: "center", valign: "middle", color: C.text2, bold: true });
    });
    arrow(bx + 1.3, 2.5, 1.45, 0.8, true);   // centre -> left branch
    arrow(bx + 2.75, 2.5, 1.5, 0.8, false);  // centre -> right branch
    arrow(bx + 1.3, 4.25, 1.45, 0.75, false); // left -> tubulopathy
    arrow(bx + 2.75, 4.25, 1.5, 0.75, true);  // right -> tubulopathy
    card(s, { x: bx + 1.35, y: 5.0, w: 2.8, h: 0.75, fill: C.accent2, transparency: 85, name: "tubulopathie" });
    txt(s, "Tubulopathie aiguë", { x: bx + 1.35, y: 5.0, w: 2.8, h: 0.75, align: "center", valign: "middle", bold: true, color: C.accent2 });
  }

  // 6 — Facteurs de risque
  {
    const s = content({
      section: S.gen, kicker: S.gen, title: "Peu de vrais facteurs de risque, un risque surestimé",
      source: "SFR-CIRTACI V2.4 §III ; van der Molen 2018 (ESUR, partie 1) ; Davenport 2020 (ACR–NKF)", keys: ["CIRTACI-REIN-2.4", "ESUR-PCAKI-1", "ACR-NKF-2020"],
      notes: "Le CIRTACI retient peu de facteurs de risque. Côté patient : l'insuffisance rénale chronique préexistante, une insuffisance rénale aiguë connue ou suspectée, et la déshydratation marquée. Côté procédure : les fortes doses en intra-artériel de premier passage, les produits de haute osmolalité, et les injections multiples dans les 48 à 72 heures. Point important : le diabète, l'âge et la metformine ne sont pas des facteurs indépendants. Ils ne comptent qu'associés à une insuffisance rénale. L'application les affiche donc en grisé, comme questions de dépistage. Enfin, l'ESUR et le consensus ACR et NKF soulignent que le risque a été surestimé, faute de groupes contrôles. Il reste incertain chez les patients les plus sévères.",
    });
    card(s, { x: M, y: 1.75, w: 6.0, h: 4.0, fill: C.accent2, transparency: 90, name: "facteurs-reconnus" });
    txt(s, "Facteurs reconnus", { x: M + 0.25, y: 1.9, w: 5.5, h: 0.5, bold: true, color: C.accent2, fontSize: 20 });
    txt(s, [
      { text: "IRC préexistante", options: { bullet: true, breakLine: true } },
      { text: "IRA connue ou suspectée", options: { bullet: true, breakLine: true } },
      { text: "Déshydratation marquée", options: { bullet: true, breakLine: true } },
      { text: "IA 1er passage à forte dose", options: { bullet: true, breakLine: true } },
      { text: "Injections multiples en 48–72 h", options: { bullet: true } },
    ], { x: M + 0.25, y: 2.5, w: 5.5, h: 3.1, paraSpaceAfter: 6 });
    card(s, { x: 6.93, y: 1.75, w: 5.8, h: 4.0, fill: C.accent6, transparency: 88, name: "non-independants" });
    txt(s, "Évalués, non indépendants", { x: 7.18, y: 1.9, w: 5.3, h: 0.5, bold: true, color: C.accent6, fontSize: 20 });
    txt(s, "Diabète · âge · metformine · HTA\nQuestions de dépistage seulement", { x: 7.18, y: 2.5, w: 5.3, h: 1.4, color: C.accent6 });
    txt(s, [{ text: "Risque surestimé ", options: { bold: true } }, { text: "faute de groupes contrôles ; incertain si DFGe < 30" }],
      { x: M, y: 5.95, w: CW, h: 0.6, color: C.text2 });
  }

  // 7 — Évaluation avant l'examen
  {
    const s = content({
      section: S.gen, kicker: S.gen, title: "Avant l'examen : quatre questions, dans l'ordre",
      source: "SFR-CIRTACI V2.4 §V–VII ; Inker 2021 (CKD-EPI) ; Schwartz 2009", keys: ["CIRTACI-REIN-2.4", "CKD-EPI-2021", "SCHWARTZ-2009"],
      notes: "Avant l'examen, l'évaluation suit quatre questions. D'abord la créatinine et le débit de filtration estimé : CKD-EPI chez l'adulte, Schwartz révisée chez l'enfant. Le CIRTACI cite CKD-EPI sans préciser la version ; nous avons choisi la version 2021 sans coefficient racial, c'est un choix du projet. Ensuite la validité du dosage : trois mois chez un patient stable, sept jours s'il est hospitalisé ou en situation aiguë. Puis le questionnaire : néphropathie connue, insuffisance rénale aiguë, déshydratation, et diabète ou hypertension comme questions de dépistage. On note aussi les traitements et une insuffisance cardiaque, qui fait adapter l'hydratation. Enfin, l'urgence : examen après la créatinine si l'état le permet, sinon hydratation après l'examen en cas d'insuffisance rénale avancée.",
    });
    const items = [
      ["Créatinine → DFGe", "CKD-EPI 2021 (adulte)\nSchwartz 2009 (enfant)"],
      ["Dosage valide ?", "3 mois si stable\n7 jours si aigu"],
      ["Terrain", "Néphropathie, IRA, déshydratation\nTraitements, insuffisance cardiaque"],
      ["Urgence", "Créatinine d'abord si possible\nSinon hydratation après"],
    ];
    items.forEach(([h, b], i) => {
      const x = M + i * 3.1;
      card(s, { x, y: 1.9, w: 2.85, h: 4.2, name: `question-${i}` });
      badge(s, x + 0.2, 2.1, i + 1);
      txt(s, h, { x: x + 0.2, y: 2.75, w: 2.5, h: 0.8, bold: true, color: C.text2, fontSize: 20 });
      txt(s, b, { x: x + 0.2, y: 3.6, w: 2.5, h: 2.3, paraSpaceAfter: 6 });
      if (i < 3) s.addShape(pres.shapes.RIGHT_ARROW, { x: x + 2.88, y: 3.8, w: 0.2, h: 0.35, fill: { color: C.accent1 }, line: { color: C.accent1 } });
    });
  }

  // 8 — Recommandations comparées
  {
    const s = content({
      section: S.gen, kicker: S.gen, title: "Les recommandations convergent sur l'essentiel",
      source: "CIRTACI V2.4 ; ESUR v10 (van der Molen 2018) ; ACR–NKF 2020 ; KDIGO (Khwaja 2012) · « — » : non traité dans le texte consulté",
      keys: ["CIRTACI-REIN-2.4", "ESUR-PCAKI-2", "ACR-NKF-2020", "KDIGO-KHWAJA-2012"], countBody: false,
      notes: "Ce tableau compare quatre textes. Sur le seuil de risque en voie veineuse, tous convergent vers un débit de filtration inférieur à 30, ou une insuffisance rénale aiguë ; le seuil passe à 45 en intra-artériel de premier passage. L'ACR et la NKF laissent la prophylaxie au cas par cas entre 30 et 44. Pour l'hydratation, le CIRTACI propose 7 à 15 millilitres par kilo de sérum salé ou de bicarbonate, l'ESUR des débits horaires précis, et tous rejettent l'hydratation orale seule. La metformine est arrêtée sous 30, en premier passage ou en cas d'insuffisance rénale aiguë. En dialyse, pas de séance supplémentaire. Le délai entre deux injections n'est chiffré que par le CIRTACI.",
    });
    const cell = (t) => ({ text: t, options: { fontSize: 14 } });
    table(s, [
      [th(""), th("CIRTACI V2.4"), th("ESUR v10 (2018)"), th("ACR–NKF 2020")],
      [th("Seuil IV", { fill: { color: HEX.accent1 } }), cell("DFGe < 30 ; IA 1er passage < 45"), cell("< 30 ; IA 1er passage ou réa < 45"), cell("IRA ou < 30 ; 30–44 au cas par cas")],
      [th("Hydratation", { fill: { color: HEX.accent1 } }), cell("7–15 mL/kg NaCl 0,9 % ou HCO3 1,4 % ; pas orale"), cell("NaCl 1 mL/kg/h 3–4 h avant et 4–6 h après, ou HCO3 3 mL/kg/h 1 h"), cell("Sérum salé IV (hors dialyse)")],
      [th("Metformine", { fill: { color: HEX.accent1 } }), cell("Arrêt 48 h si < 30, IA 1er passage ou IRA"), cell("Arrêt si < 30, IA 1er passage ou IRA ; DFGe à 48 h"), cell("—")],
      [th("Dialyse", { fill: { color: HEX.accent1 } }), cell("Pas de séance en plus"), cell("Pas d'adaptation du calendrier"), cell("Prophylaxie non indiquée en dialyse chronique")],
      [th("Délai", { fill: { color: HEX.accent1 } }), cell("4 h ; 48 h si < 30 ou dialyse"), cell("Injections multiples 48–72 h = facteur de risque"), cell("—")],
      [th("Définition", { fill: { color: HEX.accent1 } }), cell("KDIGO : +26,5 µmol/L ou ×1,5 en 48–72 h"), cell("Idem, 48–72 h"), cell("CA-AKI vs CI-AKI")],
    ], { x: M, y: 1.6, w: CW, colW: [1.75, 3.45, 3.6, 3.33], rowH: [0.45, 0.72, 0.95, 0.72, 0.72, 0.72, 0.6] });
  }

  // 9 — Algorithme
  {
    const s = content({
      section: S.gen, kicker: S.gen, title: "L'algorithme que le moteur applique",
      source: "SFR-CIRTACI V2.4 §IV–VII ; KDIGO (Khwaja 2012) ; ESUR v10 (réanimation) · règles R-REN, R-MED, R-DEL", keys: ["CIRTACI-REIN-2.4", "KDIGO-KHWAJA-2012", "ESUR-PCAKI-2"],
      countBody: false,
      notes: "Voici l'algorithme tel que le moteur de règles l'applique, question par question. Si la créatinine manque, deux cas : en urgence vitale, c'est la voie rapide Code AVC, une simple information, avec une créatinine programmée après l'examen ; sinon, un avertissement demande de doser d'abord. Si le dosage est périmé, avertissement. Si l'historique montre une insuffisance rénale aiguë selon KDIGO, le débit de filtration estimé n'est pas fiable et le patient est traité comme à risque. En hémodialyse, ni hydratation ni séance supplémentaire, avec un délai de 48 heures. Enfin, sous les seuils, l'avertissement déclenche le plan de prévention. Notez qu'aucune branche n'est bloquante : le risque rénal n'est jamais une contre-indication formelle.",
    });
    const rows = [
      ["Créatinine disponible ?", "Non", "Urgence vitale : voie rapide + créatinine après (Info) · sinon doser d'abord (Avert.)", C.accent4],
      ["Dosage valide ? 3 mois / 7 j", "Non", "Recontrôler hors urgence (Avert.)", C.accent3],
      ["IRA en cours ? (KDIGO)", "Oui", "DFGe non fiable : patient à risque (Avert.)", C.accent3],
      ["Hémodialyse ?", "Oui", "Ni hydratation ni séance en plus ; délai 48 h (Info)", C.accent4],
      ["DFGe < 30 (IV) / < 45 (IA 1er) ?", "Oui", "Hydratation 7–15 mL/kg, metformine, créatinine 48–72 h (Avert.)", C.accent3],
    ];
    rows.forEach(([q, ans, out, col], i) => {
      const y = 1.5 + i * 0.97;
      s.addShape(pres.shapes.FLOWCHART_DECISION, { x: M, y, w: 4.4, h: 0.8, fill: { color: C.background2 }, line: { color: HEX.dk2, width: 1 } });
      s.addText(q, { x: M + 0.35, y, w: 3.7, h: 0.8, fontSize: 15, bold: true, color: C.text2, align: "center", valign: "middle", margin: 0, isTextBox: true });
      s.addShape(pres.shapes.LINE, { x: M + 4.4, y: y + 0.4, w: 1.0, h: 0, line: { color: HEX.dk2, width: 1.5, endArrowType: "triangle" } });
      s.addText(ans, { x: M + 4.45, y: y + 0.02, w: 0.9, h: 0.35, fontSize: 14, bold: true, color: C.text2, align: "center", margin: 0, isTextBox: true });
      card(s, { x: M + 5.45, y: y + 0.05, w: 6.65, h: 0.7, fill: col, transparency: 86, name: `sortie-${i}` });
      s.addText(out, { x: M + 5.6, y: y + 0.05, w: 6.4, h: 0.7, fontSize: 15, color: col, bold: true, valign: "middle", margin: 0, isTextBox: true });
      if (i < 4) s.addShape(pres.shapes.LINE, { x: M + 2.2, y: y + 0.8, w: 0, h: 0.2, line: { color: HEX.dk2, width: 1.5, endArrowType: "triangle" } });
    });
    s.addText("Non → aucune mesure rénale (Info si réanimation avec DFGe 30–44) · jamais de blocage pour motif rénal", {
      x: M, y: 6.4, w: CW, h: 0.35, fontSize: 15, italic: true, color: C.text2, margin: 0, isTextBox: true });
  }

  // 10 — Protocoles
  {
    const s = content({
      section: S.gen, kicker: S.gen, title: "Protocoles cérébraux : voie IV, ≥ 350 mg I/mL",
      source: "Dr DKHIL 2026 ; fiches neuro 17–21 (Neurologie-33-44.pdf) · * débit fiche 17 : choix du projet", keys: ["DKHIL-2026", "NEURO-FICHES", "PROJET"],
      countBody: false,
      notes: "En scanner, l'injection est toujours veineuse ; la voie intra-artérielle concerne l'angiographie conventionnelle, hors de notre périmètre, comme l'a précisé le Docteur DKHIL. Les deux protocoles centraux sont l'angioscanner des troncs supra-aortiques, 80 millilitres à 3 millilitres par seconde sur un cathéter 18 G, et le scanner de perfusion, 50 millilitres à 5 millilitres par seconde sur un 16 G, avec une acquisition de 40 secondes. Les fiches 17 à 21 complètent : scanner cérébral, angioscanners artériel et veineux avec leurs repères de déclenchement, et angioscanner de mort encéphalique à 2 millilitres par kilo. Le débit de la fiche 17 n'y est pas chiffré : la plage de 2 à 3 est un choix du projet, signalé comme tel.",
    });
    table(s, [
      [th("Examen"), th("Volume"), th("Débit"), th("Cathéter"), th("Acquisition")],
      [{ text: "Angioscanner TSA", options: { bold: true } }, "80 mL (60–80)", "3 mL/s (3–4)", "18 G", "Bolus tracking"],
      [{ text: "Perfusion (CTP)", options: { bold: true } }, "50 mL (35–50)", "5 mL/s (5–10)", "16 G", "40 s (fiche 20)"],
      ["F17 Scanner cérébral", "50–80 mL", "2–3 mL/s*", "20 G", "Spirale répétée"],
      ["F18 Angio artériel", "60–80 mL", "3–4 mL/s", "18 G", "C5, 140 UH"],
      ["F19 Angio veineux", "60–80 mL", "3–4 mL/s", "18 G", "C2, 120 UH"],
      ["F21 Mort encéphalique", "2 mL/kg", "3 mL/s", "18 G", "≥ 3 hélices"],
    ], { x: M, y: 1.65, w: CW, colW: [3.3, 2.2, 2.2, 1.6, 2.83], rowH: 0.56 });
    s.addText("Angiographie conventionnelle : voie IA, hors scanner", { x: M, y: 5.85, w: CW, h: 0.45, fontSize: 18, italic: true, color: C.text2, margin: 0, isTextBox: true });
  }

  // 11 — Calculs
  {
    const s = content({
      section: S.gen, kicker: S.gen, title: "Trois calculs que l'application fait à chaque fois",
      source: "SFR-CIRTACI V2.4 (ALADA) ; Nakaura 2011 ; Taguchi 2017 (scanner abdominal et hépatique)", keys: ["CIRTACI-REIN-2.4", "LOWKV-2011", "LOWKV-2017"],
      notes: "Trois calculs reviennent à chaque examen. La dose d'iode est le volume multiplié par la concentration : 50 millilitres à 350 milligrammes par millilitre donnent 17,5 grammes pour la perfusion. Avec l'angioscanner des troncs supra-aortiques, 80 millilitres, on atteint 45,5 grammes sur la séance, et c'est ce cumul que notre registre de 72 heures affiche. La durée d'injection est le volume divisé par le débit : 10 secondes pour la perfusion. Le principe ALADA du CIRTACI demande la plus petite dose de qualité diagnostique. Un levier existe : la basse tension, de 80 à 100 kilovolts, rapproche l'énergie moyenne du seuil K de l'iode. Les études publiées concernent l'abdomen et le foie : l'appliquer au cerveau reste une extrapolation à valider.",
    });
    const stats = [["17,5 g", "CTP : 50 mL × 350 mg/mL"], ["45,5 g", "TSA + CTP : 80 + 50 mL"], ["10 s", "Durée : 50 mL ÷ 5 mL/s"]];
    stats.forEach(([big, small], i) => {
      const x = M + i * 2.75;
      card(s, { x, y: 1.75, w: 2.5, h: 2.6, name: `stat-${i}` });
      s.addText(big, { x, y: 1.95, w: 2.5, h: 1.2, fontSize: 48, bold: true, color: C.accent1, align: "center", valign: "middle", margin: 0, isTextBox: true });
      txt(s, small, { x: x + 0.15, y: 3.25, w: 2.2, h: 1.0, align: "center", fontSize: 18 });
    });
    txt(s, [{ text: "ALADA : ", options: { bold: true } }, { text: "la plus petite dose de qualité diagnostique" }], { x: M, y: 4.75, w: 8.0, h: 0.9 });
    card(s, { x: 9.1, y: 1.75, w: 3.63, h: 4.6, fill: C.accent4, transparency: 88, name: "basse-tension" });
    txt(s, "Levier basse tension", { x: 9.3, y: 1.95, w: 3.2, h: 0.5, bold: true, color: C.accent4, fontSize: 20 });
    txt(s, "80–100 kV : plus d'atténuation par gramme d'iode\nPreuves : abdomen, foie\nCerveau : à valider", { x: 9.3, y: 2.6, w: 3.2, h: 3.5, paraSpaceAfter: 8 });
  }

  // 12 — Panorama
  pres.addSection({ title: S.art });
  {
    const s = content({
      section: S.art, kicker: S.art, title: "Trois familles d'outils, chacune incomplète",
      source: "Documentation Guerbet et Bayer ; James 2022 ; Park 2023 ; Yuan 2023 ; CIRTACI V2.4", keys: ["VENDOR-GUERBET-CC", "VENDOR-BAYER-P3T", "CONTRAST-RISK-2022", "KR-EALERT-2023", "YUAN-EHR-LIMIT", "CIRTACI-REIN-2.4"],
      notes: "L'état de l'art se répartit en trois familles. D'abord les logiciels des fabricants d'injecteurs. Contrast and Care de Guerbet collecte les données d'injection, alerte sur un débit de filtration bas et trace les lots par code-barres. Certegra P3T de Bayer personnalise le dosage pour le cœur, les artères pulmonaires et l'abdomen. Ces outils sont liés au matériel du fabricant. Ensuite, les alertes dans le dossier informatisé : l'essai Contrast RISK en cardiologie interventionnelle, l'alerte électronique coréenne en scanner ambulatoire, qui a amélioré la détection sans changer le pronostic, et une limite de contraste qui a réduit les doses sans réduire les IRA associées. Enfin, les recommandations et calculateurs, qui ne s'intègrent pas au flux de travail.",
    });
    const fams = [
      ["Logiciels de fabricants", "Injections, alertes DFGe, lots (Guerbet)\nDosage hors neuro (Bayer)", "Liés au matériel"],
      ["Alertes dans le dossier", "Cardiologie interventionnelle (2022)\nScanner ambulatoire, Corée (2023)", "Meilleure détection, pronostic inchangé"],
      ["Guides et calculateurs", "CIRTACI, ESUR, ACR–NKF\nCalculateurs de DFGe", "Hors flux de travail"],
    ];
    fams.forEach(([h, b, lim], i) => {
      const x = M + i * 4.1;
      card(s, { x, y: 1.75, w: 3.8, h: 4.75, name: `famille-${i}` });
      badge(s, x + 0.25, 1.95, i + 1);
      txt(s, h, { x: x + 0.25, y: 2.6, w: 3.4, h: 0.5, bold: true, color: C.text2, fontSize: 20 });
      txt(s, b, { x: x + 0.25, y: 3.2, w: 3.4, h: 2.0, paraSpaceAfter: 6 });
      txt(s, lim, { x: x + 0.25, y: 5.4, w: 3.4, h: 0.9, italic: true, color: C.accent2 });
    });
  }

  // 13 — Matrice
  {
    const s = content({
      section: S.art, kicker: S.art, title: "Aucun outil recensé ne couvre tout le parcours",
      source: "Même corpus que la diapositive précédente · ? : non documenté dans les sources consultées", keys: ["VENDOR-GUERBET-CC", "KR-EALERT-2023", "CIRTACI-REIN-2.4"],
      countBody: false,
      notes: "Cette matrice croise six fonctions avec les trois familles et notre application. Un point d'interrogation signifie que la fonction n'est pas documentée dans les sources que nous avons lues, pas qu'elle est absente. Les logiciels de fabricants couvrent bien la traçabilité. Les alertes du dossier informatisé couvrent le suivi de la créatinine après l'examen, comme l'étude coréenne. Mais aucun outil recensé ne combine les protocoles de scanner cérébral, les règles rénales du CIRTACI, la détection d'une insuffisance rénale aiguë en cours, le suivi après l'examen et le contexte tunisien, avec la pharmacovigilance nationale et l'indépendance vis-à-vis du matériel. C'est exactement l'espace que vise notre application.",
    });
    const Y = { text: "✔", options: { color: HEX.accent5, bold: true, align: "center" } };
    const N = { text: "✘", options: { color: HEX.accent2, bold: true, align: "center" } };
    const Q = { text: "?", options: { color: HEX.accent6, bold: true, align: "center" } };
    const P = { text: "partiel", options: { color: HEX.accent3, align: "center" } };
    table(s, [
      [th("Fonction"), th("Fabricants", { align: "center" }), th("Alertes dossier", { align: "center" }), th("Calculateurs", { align: "center" }), th("INES", { align: "center", fill: { color: HEX.accent1 } })],
      ["Protocoles scanner cérébral", Q, N, N, Y],
      ["Règles rénales CIRTACI", Q, N, N, Y],
      ["Détection d'une IRA en cours", Q, Q, N, Y],
      ["Suivi de la créatinine après", Q, Y, N, Y],
      ["Traçabilité lot et volume", Y, N, N, Y],
      ["Contexte tunisien, sans matériel imposé", N, N, P, Y],
    ], { x: M, y: 1.65, w: CW, colW: [4.53, 1.9, 2.1, 1.9, 1.7], rowH: 0.55 });
    card(s, { x: M, y: 5.75, w: CW, h: 0.85, fill: C.accent1, transparency: 85, name: "positionnement" });
    s.addText("Notre positionnement : réunir ces six fonctions dans un seul parcours", { x: M + 0.25, y: 5.75, w: CW - 0.5, h: 0.85, fontSize: 20, bold: true, color: C.text2, valign: "middle", margin: 0, isTextBox: true });
  }

  // 14 — Architecture
  pres.addSection({ title: S.app });
  {
    const s = content({
      section: S.app, kicker: S.app, title: "Architecture : 5 étapes, 3 couches, règles externalisées",
      source: "Dépôt du projet (app/) · HL7 FHIR R4, CDS Hooks", keys: ["PROJET"], countBody: false,
      notes: "L'application est écrite en C++20 avec Qt 6. Elle se lit en trois couches. En haut, l'interface suit les cinq étapes du parcours : patient, produit, protocole, vérification et traçabilité. Au milieu, le cœur métier : le moteur de 44 règles, dont les textes, niveaux et sources sont dans des fichiers JSON séparés du code, le module rénal qui calcule le débit de filtration, détecte une insuffisance rénale aiguë et construit le plan de prévention, et les calculs de dose. En bas, la base SQLite avec un journal d'audit chaîné par empreintes SHA-256, et les exports normalisés : FHIR R4, CDS Hooks et fiche de pharmacovigilance. Le principe reste le même partout : l'application informe, calcule et signale ; le clinicien décide.",
    });
    const layers = [
      ["Interface Qt", ["1 Patient", "2 Produit", "3 Protocole", "4 Vérification", "5 Traçabilité"], C.accent1],
      ["Cœur métier C++20", ["Moteur : 44 règles (JSON)", "Module rénal", "Calculs dose et durée", "Références et provenance"], C.text2],
      ["Données et échanges", ["SQLite + audit SHA-256", "FHIR R4", "CDS Hooks", "Fiche CNPV"], C.accent6],
    ];
    layers.forEach(([name, boxes, col], i) => {
      const y = 1.7 + i * 1.6;
      card(s, { x: M, y, w: CW, h: 1.35, fill: col, transparency: 88, name: `couche-${i}` });
      s.addText(name, { x: M + 0.2, y, w: 2.4, h: 1.35, fontSize: 18, bold: true, color: col, valign: "middle", margin: 0, isTextBox: true });
      const bw = (CW - 2.8 - 0.2 * boxes.length) / boxes.length;
      boxes.forEach((b, j) => {
        const x = M + 2.7 + j * (bw + 0.2);
        s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x, y: y + 0.25, w: bw, h: 0.85, rectRadius: 0.06, fill: { color: C.background1 }, line: { color: col, width: 1 } });
        s.addText(b, { x, y: y + 0.25, w: bw, h: 0.85, fontSize: 15, color: C.text1, align: "center", valign: "middle", margin: 0.04, isTextBox: true });
      });
    });
    s.addText("L'application informe, calcule et signale ; le clinicien décide", { x: M, y: 6.45, w: CW, h: 0.4, fontSize: 18, italic: true, color: C.text2, margin: 0, isTextBox: true });
  }

  // 15 — Patient + profil
  {
    const s = content({
      section: S.app, kicker: S.app, title: "Étape Patient : IRA en cours détectée, profil sourcé",
      source: "Capture de l'application, cas N3 (synthétique) · KDIGO (Khwaja 2012) ; Chen 2013 ; CIRTACI V2.4", keys: ["KDIGO-KHWAJA-2012", "CHEN-KGFR-2013", "CIRTACI-REIN-2.4"],
      notes: "Voici l'étape Patient sur le cas N3, un patient hospitalisé dont la créatinine passe de 80 à 140 micromoles par litre en 36 heures. L'application lit l'historique, reconnaît une insuffisance rénale aiguë de stade 1 selon KDIGO, et l'écrit en rouge : le débit de filtration estimé n'est pas fiable, car la créatinine n'est pas stable. Elle affiche à titre d'information un débit cinétique selon Chen, avec son hypothèse de calcul. En dessous, le profil de risque sépare les facteurs reconnus par le CIRTACI des éléments évalués mais non indépendants, en grisé. Chaque ligne a un bouton Pourquoi, qui ouvre la source exacte. Ce n'est pas un score : nous avons refusé d'en inventer un.",
    });
    await shot(s, "N3_1_patient_dfg.png", [62, 262, 1441, 350], { x: M, y: 1.6, w: CW, h: 0.8, alt: "Bandeau DFGe du cas N3 : IRA en cours, DFGe non fiable, DFG cinétique" });
    s.addText("Profil de risque : facteurs CIRTACI ; non indépendants en grisé", { x: M, y: 2.5, w: 5.4, h: 0.6, fontSize: 14, bold: true, color: C.text2, margin: 0, isTextBox: true });
    await shot(s, "N3_1_patient_profil_renal.png", [51, 237, 791, 712], { x: M, y: 3.15, w: 5.4, h: 3.6, alt: "Profil de risque rénal du cas N3" });
    s.addText("« Pourquoi ? » : règle, source, version, date de revue", { x: 6.3, y: 2.5, w: 6.43, h: 0.6, fontSize: 14, bold: true, color: C.text2, margin: 0, isTextBox: true });
    await shot(s, "N3_pourquoi_R-REN-12.png", [0, 70, 960, 480], { x: 6.3, y: 3.15, w: 6.43, h: 3.6, alt: "Fenêtre de provenance de la règle R-REN-12" });
  }

  // 16 — Vérification
  {
    const s = content({
      section: S.app, kicker: S.app, title: "Vérification : trois niveaux, dérogation tracée",
      source: "Captures, cas Q8 et N2 (synthétiques) · Lerondeau 2016 ; CIRTACI V2.4 ; Décret 93-1155", keys: ["LERONDEAU-2016", "CIRTACI-REIN-2.4", "DECRET-93-1155"],
      notes: "L'étape Vérification classe chaque alerte en trois niveaux : bloquante en rouge, avertissement en orange, information en bleu. En haut, le cas Q8 : un patient allergique à l'Omnipaque, à qui l'on propose du Mediscan. Les deux sont de l'iohexol, la même molécule : l'application bloque, et une prémédication ne lève pas ce blocage. En bas, le cas N2 : un Code AVC chez un patient insuffisant rénal chronique. Les deux avertissements sont acquittés, chacun avec l'identité du médecin et un motif écrit, ce qu'exige le code de déontologie. L'examen peut alors être signé. L'application n'empêche pas de soigner : elle oblige seulement à tracer la décision.",
    });
    s.addText("Bloquante · cas Q8 : allergie à l'iohexol, Mediscan = iohexol", { x: M, y: 1.55, w: CW, h: 0.4, fontSize: 16, bold: true, color: C.accent2, margin: 0, isTextBox: true });
    await shot(s, "Q8_4_verification.png", [34, 260, 2196, 590], { x: M, y: 1.95, w: CW, h: 1.85, alt: "Alerte bloquante R-ALL-01, cas Q8" });
    s.addText("Avertissements acquittés avec motif · cas N2 : Code AVC, IRC", { x: M, y: 3.95, w: CW, h: 0.4, fontSize: 16, bold: true, color: C.accent3, margin: 0, isTextBox: true });
    await shot(s, "N2_4_verification_derogation.png", [34, 410, 2196, 745], { x: M, y: 4.35, w: CW, h: 2.5, alt: "Avertissements R-REN-02 et R-REN-03 acquittés, cas N2" });
  }

  // 17 — Innovations + traçabilité
  {
    const s = content({
      section: S.app, kicker: S.app, title: "Six apports, de l'avant à l'après-examen",
      source: "KDIGO (Khwaja 2012) ; Chen 2013 ; Davenport 2020 ; CIRTACI V2.4 ; Nakaura 2011 · règles R-REN-11 à 15, R-DOS-01/02", keys: ["KDIGO-KHWAJA-2012", "CHEN-KGFR-2013", "ACR-NKF-2020", "CIRTACI-REIN-2.4", "LOWKV-2011"],
      notes: "Voici nos six apports. Un : détecter une insuffisance rénale aiguë en cours à partir de l'historique, avec le débit cinétique en information. Deux : une boucle de suivi, où la créatinine de contrôle à 48 ou 72 heures est saisie et comparée ; si elle monte, l'application parle d'IRA associée au contraste, causalité non établie, et prépare la déclaration. Trois : la voie rapide Code AVC, qui n'ajoute aucun champ obligatoire. Quatre : le registre d'iode sur 72 heures. Cinq : un conseil de basse tension, seulement informatif, dont l'affichage et l'acceptation sont tracés, et qui ne modifie jamais le protocole. Six : la provenance de chaque règle. Côté traçabilité : lot, volume réel, rapport PDF, plan FHIR et brouillon de déclaration.",
    });
    const items = [
      ["IRA en cours", "KDIGO + DFG cinétique"], ["Suivi après examen", "CA-AKI, causalité non établie"],
      ["Voie rapide AVC", "0 champ obligatoire ajouté"], ["Registre d'iode 72 h", "Cumul sur la séance"],
      ["Basse tension", "Conseil informatif tracé"], ["Provenance", "« Pourquoi ? » sur chaque règle"],
    ];
    items.forEach(([h, b], i) => {
      const col = i % 3, row = Math.floor(i / 3);
      const x = M + col * 4.1, y = 1.7 + row * 2.0;
      card(s, { x, y, w: 3.8, h: 1.75, name: `apport-${i}` });
      badge(s, x + 0.2, y + 0.2, i + 1);
      txt(s, h, { x: x + 0.85, y: y + 0.18, w: 2.85, h: 0.55, bold: true, color: C.text2, fontSize: 20 });
      txt(s, b, { x: x + 0.85, y: y + 0.8, w: 2.85, h: 0.85 });
    });
    card(s, { x: M, y: 5.85, w: CW, h: 0.8, fill: C.accent5, transparency: 88, name: "tracabilite" });
    txt(s, [{ text: "Traçabilité : ", options: { bold: true } }, { text: "lot, volume, PDF, FHIR, brouillon CNPV" }],
      { x: M + 0.25, y: 5.85, w: CW - 0.5, h: 0.8, valign: "middle", color: C.accent5 });
  }

  // 18 — Validation
  {
    const s = content({
      section: S.app, kicker: S.app, title: "Validation sur 19 vignettes : 0 contre-indication manquée",
      source: "docs/VALIDATION_REPORT.md ; app/tests/vignettes · cas du quiz CONTRAST-QUEST et cas neuro synthétiques", keys: ["PROJET"],
      countBody: false,
      notes: "Nous avons testé l'application sur 19 vignettes : les dix cas du quiz, plus une variante, et huit cas de neuro-imagerie. Chaque cas est un fichier, rejoué automatiquement à chaque compilation. Le critère reprend la notation asymétrique du quiz, où manquer une contre-indication coûte deux points. Résultat : 19 verdicts sur 19 identiques à l'attendu, et aucune contre-indication manquée. Il faut être honnête sur la portée de ce chiffre. Les cas, les réponses attendues et le code ont été écrits par la même équipe : c'est une vérification de cohérence interne, pas une validation clinique. La prochaine étape est une relecture des réponses attendues par des cliniciens, puis une évaluation prospective.",
    });
    const res = fs.readFileSync(path.join(ROOT, "app/build/vignette_results.md"), "utf8").split("\n")
      .filter((l) => /^\| [QN]\d/.test(l)).map((l) => l.split("|").map((c) => c.trim()));
    const label = { POSSIBLE: ["Possible", HEX.accent5], PRECAUTIONS: ["Précautions", HEX.accent3], CONTRE_INDIQUE: ["Contre-indiqué", HEX.accent2] };
    const v = (k) => ({ text: label[k][0], options: { color: label[k][1], bold: true } });
    const rows = res.map((r) => [r[1], v(r[2]), v(r[3])]);
    const hdr = [th("Cas"), th("Attendu"), th("Obtenu")];
    table(s, [hdr, ...rows.slice(0, 10)], { x: 4.75, y: 1.6, w: 3.9, colW: [0.7, 1.6, 1.6], rowH: 0.45 });
    table(s, [hdr, ...rows.slice(10)], { x: 8.83, y: 1.6, w: 3.9, colW: [0.7, 1.6, 1.6], rowH: 0.45 });
    s.addText("19/19", { x: M, y: 1.6, w: 3.8, h: 1.1, fontSize: 60, bold: true, color: C.accent1, margin: 0, isTextBox: true });
    s.addText("verdicts identiques", { x: M, y: 2.7, w: 3.8, h: 0.45, fontSize: 18, color: C.text1, margin: 0, isTextBox: true });
    s.addText("0", { x: M, y: 3.3, w: 3.8, h: 1.1, fontSize: 60, bold: true, color: C.accent5, margin: 0, isTextBox: true });
    s.addText("contre-indication manquée", { x: M, y: 4.4, w: 3.8, h: 0.45, fontSize: 18, color: C.text1, margin: 0, isTextBox: true });
    card(s, { x: M, y: 5.1, w: 3.8, h: 1.6, fill: C.accent3, transparency: 88, name: "limite" });
    s.addText("Cohérence interne, pas validation clinique : mêmes auteurs pour cas, attentes et code", { x: M + 0.15, y: 5.15, w: 3.5, h: 1.5, fontSize: 16, color: C.accent3, valign: "middle", margin: 0, isTextBox: true });
  }

  // 19 — Démonstration (réponse au cas)
  {
    const s = content({
      section: S.app, kicker: S.app, title: "Réponse au cas Mongi : possible, avec précautions",
      source: "Captures, cas Q4 (synthétique) · SFR-CIRTACI V2.4 §III, §VII", keys: ["CIRTACI-REIN-2.4"],
      notes: "Revenons au cas du début, Monsieur Mongi. La réponse est : injection possible, avec précautions. À gauche, le profil de risque : le seul vrai facteur est l'insuffisance rénale chronique, avec un débit sous 30 en voie veineuse ; le diabète, l'hypertension et la metformine sont en grisé, non indépendants. À droite, deux avertissements : risque d'IRA post-contraste avec hydratation, et arrêt de la metformine pendant 48 heures. En bas, le plan de prévention, calculé pour 82 kilos : 574 à 1 230 millilitres de sérum, arrêt de la metformine, délai de 48 heures avant une nouvelle injection, et créatinine de contrôle à 48 ou 72 heures. Chaque ligne porte sa source. La décision reste au médecin, qui acquitte et signe.",
    });
    s.addText("Profil : seul facteur reconnu = IRC", { x: M, y: 1.5, w: 5.2, h: 0.4, fontSize: 16, bold: true, color: C.text2, margin: 0, isTextBox: true });
    await shot(s, "Q4_1_patient_profil_renal.png", [51, 237, 791, 712], { x: M, y: 1.95, w: 5.2, h: 3.6, alt: "Cas Q4 : profil de risque" });
    s.addText("Deux avertissements, à acquitter avec motif", { x: 6.0, y: 1.5, w: 6.73, h: 0.4, fontSize: 16, bold: true, color: C.accent3, margin: 0, isTextBox: true });
    await shot(s, "Q4_4_verification.png", [40, 425, 1130, 735], { x: 6.0, y: 1.95, w: 6.73, h: 3.6, alt: "Cas Q4 : avertissements R-REN-03 et R-MED-01" });
    card(s, { x: M, y: 5.75, w: CW, h: 0.9, fill: C.text2, name: "reponse" });
    s.addText("Hydratation IV 7–15 mL/kg · arrêt metformine 48 h · créatinine à 48–72 h", { x: M + 0.25, y: 5.75, w: CW - 0.5, h: 0.9, fontSize: 20, bold: true, color: C.background1, valign: "middle", margin: 0, isTextBox: true });
  }

  // 20 — Perspectives + conclusion
  pres.addSection({ title: S.persp });
  {
    const s = content({
      section: S.persp, kicker: S.persp, title: "Perspectives et conclusion",
      source: "HL7 CQL / FHIR Clinical Reasoning ; ANMPS · plan d'évaluation du projet", keys: ["PCT-ANMPS", "PROJET"],
      notes: "Pour la suite, nous voyons sept chantiers. Exprimer les règles en langage standard, CQL et FHIR Clinical Reasoning, pour qu'elles soient partagées. Recevoir la créatinine directement du laboratoire par message HL7. Évaluer l'outil de façon prospective au service, avec une étude d'utilisabilité auprès des manipulateurs. Étudier la cystatine C. N'entraîner de modèle d'apprentissage qu'avec des données réelles et un accord éthique. Et faire évaluer l'outil par l'ANMPS avant tout usage clinique. Pour conclure, trois messages. Le risque rénal se gère par des règles simples et sourcées. Détecter et suivre comptent autant que prévenir. Et l'outil informe, mais c'est le clinicien qui décide. Merci de votre attention.",
    });
    txt(s, "Perspectives", { x: M, y: 1.65, w: 6, h: 0.5, bold: true, color: C.text2, fontSize: 20 });
    txt(s, [
      "Règles en CQL / FHIR", "Créatinine du labo (HL7)", "Étude prospective",
      "Cystatine C", "ML sur données approuvées", "Évaluation ANMPS avant usage", "Utilisabilité (manipulateurs)",
    ].map((t, i, a) => ({ text: t, options: { bullet: true, breakLine: i < a.length - 1 } })), { x: M, y: 2.25, w: 6, h: 4.4, paraSpaceAfter: 6 });
    const msgs = ["Le risque rénal se gère par des règles simples et sourcées", "Détecter et suivre comptent autant que prévenir", "L'outil informe ; le clinicien décide"];
    msgs.forEach((m, i) => {
      const y = 1.65 + i * 1.65;
      card(s, { x: 7.0, y, w: 5.73, h: 1.45, fill: C.text2, name: `message-${i}` });
      badge(s, 7.2, y + 0.45, i + 1, C.accent1);
      txt(s, m, { x: 7.9, y: y + 0.1, w: 4.6, h: 1.25, valign: "middle", bold: true, color: C.background1, fontSize: 20 });
    });
  }

  // Annexes
  pres.addSection({ title: S.ann });
  // A1–A2 — Règles du pivot rénal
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
    const rowsAll = pick.map((code) => {
      const r = rules.find((x) => x.code === code);
      src(r.source_key);
      return [{ text: code, options: { bold: true } }, { text: lvl[r.niveau][0], options: { color: lvl[r.niveau][1], bold: true } }, cond[code], r.source_key];
    });
    for (const [part, chunk] of [[1, rowsAll.slice(0, 7)], [2, rowsAll.slice(7)]]) {
      const s = content({
        section: S.ann, kicker: "Annexe A", title: `Règles du volet rénal (${part}/2)`,
        source: "app/data/rules.json · liste complète des 44 règles : CANONICAL_SPEC.md", keys: [], countBody: false,
        notes: "Cette annexe liste les règles du volet rénal, avec leur niveau, leur condition de déclenchement et la clé de leur source dans le fichier de références. Les règles R-REN-11 à 15, R-DOS-01 et 02, R-ALL-03 et R-PRG-01 ont été ajoutées pendant ce projet ; R-REN-09 et R-DEL-01 ont été révisées en version 2. Aucune règle rénale n'est bloquante : conformément au CIRTACI et au consensus ACR et NKF, l'insuffisance rénale n'est pas une contre-indication formelle à l'injection. La liste complète des 44 règles, avec leur politique de dérogation, figure dans la spécification canonique du dépôt. Chaque règle porte une version et une date de dernière revue.",
      });
      table(s, [[th("Règle"), th("Niveau"), th("Condition"), th("Source")], ...chunk], { x: M, y: 1.6, w: CW, colW: [1.6, 2.0, 5.8, 2.73], rowH: 0.62 });
    }
  }
  // A3 — Équations
  {
    const s = content({
      section: S.ann, kicker: "Annexe B", title: "Équations implémentées",
      source: "Inker 2021 ; Schwartz 2009 ; Khwaja 2012 ; Chen 2013 et Chen 2019 (équation 8)", keys: ["CKD-EPI-2021", "SCHWARTZ-2009", "KDIGO-KHWAJA-2012", "CHEN-KGFR-2013", "CHEN-2019"],
      countBody: false,
      notes: "Voici les équations codées dans l'application. CKD-EPI 2021 sans coefficient racial chez l'adulte, avec la créatinine en milligrammes par décilitre. Schwartz révisée 2009 chez l'enfant, qui exige la taille. Les critères KDIGO pour détecter une insuffisance rénale aiguë sur l'historique. Et le débit cinétique de Chen, dans la forme reprise par Chen et Chiaramonte en 2019, équation 8, qui suppose une hausse maximale journalière de la créatinine ; par défaut nous l'estimons avec un volume de distribution de 0,5 litre par kilo, et cette hypothèse est affichée. Chaque équation est couverte par des tests unitaires, avec des valeurs calculées à la main.",
    });
    const eq = [
      ["CKD-EPI 2021", "142 × min(Scr/κ, 1)^α × max(Scr/κ, 1)^−1,200 × 0,9938^âge × 1,012 [F]\nκ = 0,7 (F) / 0,9 (H) ; α = −0,241 (F) / −0,302 (H) ; Scr en mg/dL"],
      ["Schwartz 2009", "DFGe = 0,413 × taille (cm) / Scr (mg/dL)"],
      ["KDIGO", "IRA si +26,5 µmol/L en 48 h ou ×1,5 la base en 7 jours"],
      ["DFG cinétique", "KeGFR = (SScr × eGFRss / Cr moyenne) × (1 − ΔCr / (ΔCrmax/j × Δt))"],
    ];
    eq.forEach(([h, b], i) => {
      const y = 1.65 + i * 1.3;
      card(s, { x: M, y, w: CW, h: 1.15, name: `equation-${i}` });
      s.addText(h, { x: M + 0.2, y, w: 2.6, h: 1.15, fontSize: 18, bold: true, color: C.text2, valign: "middle", margin: 0, isTextBox: true });
      s.addText(b, { x: M + 2.9, y, w: CW - 3.1, h: 1.15, fontSize: 16, color: C.text1, valign: "middle", margin: 0, isTextBox: true });
    });
  }
  // A4 — Glossaire
  {
    const s = content({
      section: S.ann, kicker: "Annexe C", title: "Glossaire", source: "", keys: [], countBody: false,
      notes: "Ce glossaire reprend les abréviations utilisées dans la présentation. Nous avons gardé les termes français du CIRTACI quand ils existent, comme IRA post-contraste ou DFGe, et les sigles anglais quand ils sont consacrés, comme CA-AKI et CI-AKI du consensus ACR et NKF, ou FHIR et CDS Hooks pour l'interopérabilité. Le principe ALADA signifie utiliser la dose la plus faible qui permet un diagnostic. La CNPV désigne le Centre national de pharmacovigilance en Tunisie, et l'ANMPS l'Agence nationale du médicament et des produits de santé. Les unités Hounsfield mesurent la densité au scanner, et donc le rehaussement apporté par l'iode.",
    });
    const g = [
      ["PCI", "Produit de contraste iodé"], ["IRA-PC", "IRA post-contraste (PC-AKI)"], ["CA-AKI", "IRA associée au contraste"],
      ["CI-AKI", "IRA induite par le contraste"], ["DFGe", "Débit de filtration glomérulaire estimé"], ["KDIGO", "Kidney Disease: Improving Global Outcomes"],
      ["CTP", "Scanner de perfusion cérébrale"], ["TSA", "Troncs supra-aortiques"], ["ALADA", "As Low As Diagnostically Acceptable"],
      ["UH", "Unités Hounsfield"], ["CNPV", "Centre national de pharmacovigilance"], ["ANMPS", "Agence nationale du médicament"],
      ["FHIR", "Standard HL7 d'échange de données"], ["CDS Hooks", "Alertes d'aide à la décision"],
    ];
    const half = Math.ceil(g.length / 2);
    [g.slice(0, half), g.slice(half)].forEach((col, ci) => {
      table(s, col.map(([a, b]) => [{ text: a, options: { bold: true, color: HEX.dk2 } }, b]), { x: M + ci * 6.15, y: 1.6, w: 5.95, colW: [1.6, 4.35], rowH: 0.6 });
    });
  }

  // Références (verified only, every key used above)
  finish(); current = null;
  pres.addSection({ title: "Références" });
  const order = [...usedRefs].filter((k) => k !== "PROJET");
  const per = 7;
  for (let p = 0; p * per < order.length; p++) {
    slideNo += 1;
    const s = pres.addSlide({ masterName: "CONTENU", sectionTitle: "Références" });
    s.addText("Références", { placeholder: "kicker" });
    s.addText(`Références (${p + 1}/${Math.ceil(order.length / per)})`, { placeholder: "title" });
    s.addText("Style Vancouver · toutes vérifiées (PubMed, PDF du dépôt ou documentation primaire)", { placeholder: "source" });
    const chunk = order.slice(p * per, (p + 1) * per);
    s.addText(chunk.map((k, i) => ({
      text: `${p * per + i + 1}. ${REFS[k].citation_vancouver}${REFS[k].doi ? " doi:" + REFS[k].doi : ""}`,
      options: { breakLine: i < chunk.length - 1 },
    })), { x: M, y: 1.6, w: CW, h: 5.2, fontSize: 14, color: C.text1, valign: "top", paraSpaceAfter: 6, margin: 0, isTextBox: true });
    s.addNotes("Les références sont listées dans l'ordre de leur première apparition, en style Vancouver. Chacune a été vérifiée : soit dans PubMed avec son identifiant et son DOI, soit dans le PDF présent dans le dépôt du projet, soit dans la documentation primaire du fabricant pour les logiciels commerciaux. Les références que nous n'avons pas pu vérifier, comme la fiche allergie du CIRTACI dans sa version exacte, le texte précis des recommandations américaines 2026 sur l'AVC, ou le numéro de la loi relative à la pharmacovigilance, n'apparaissent pas sur les diapositives. Elles sont listées, avec ce qui reste à confirmer, dans le fichier des questions ouvertes du dossier de présentation.");
  }

  if (warnings.length) console.warn("QA warnings:\n  " + warnings.join("\n  "));
  await pres.writeFile({ fileName: OUT });
  const { applyTheme } = require("./tools/apply_theme.js");
  await applyTheme(OUT, THEME);
  console.log(`wrote ${OUT} (${slideNo} slides, ${order.length} references)`);
}

build().catch((e) => { console.error(e); process.exit(1); });
