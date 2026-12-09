// Builds presentation/Presentation_PCI_IRA.pptx from code (pptxgenjs).
// Run from presentation/ after `ctest` (reads app/build/vignette_results.md):  npm install && node build_deck.js
//
// Storyline: problem (CONTEXT.md §1) → the Mongi case walked through the app's five steps → why those answers
// (généralités) → existing tools → how it is built → are the CONTEXT.md success criteria met? → perspectives.
//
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

function darkSlide(section, title, body, notes, cap) {
  close();
  slideNo += 1;
  const s = track(pres.addSlide({ masterName: "TITRE", sectionTitle: section }), slideNo, cap);
  s.addText(title, { placeholder: "title" });
  if (body) s.addText(body, { placeholder: "body" });
  s.addNotes(notes); checkNotes(slideNo, notes);
  pending = s;
  return s;
}

// ---------- drawing helpers ----------
function txt(s, text, opts) {
  s.addText(Array.isArray(text) ? text : [{ text }], { fontSize: 20, color: C.text1, valign: "top", margin: 0.05, isTextBox: true, ...opts });
}

function card(s, { x, y, w, h, fill = C.background2, transparency = 0, name, line }) {
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, {
    x, y, w, h, rectRadius: 0.08, fill: { color: fill, transparency },
    line: line ? { color: line, width: 2.5 } : { color: fill, transparency }, objectName: name,
  });
}

// Numbered circle: the deck's visual motif (not counted as words). Numbers 1–5 always mean the app's five steps.
function badge(s, x, y, label, color = C.accent1, d = 0.5) {
  s.addShape(pres.shapes.OVAL, { x, y, w: d, h: d, fill: { color }, line: { color } });
  s.raw(String(label), { x, y, w: d, h: d, fontSize: d >= 0.6 ? 20 : 16, bold: true, color: C.background1, align: "center", valign: "middle", margin: 0, isTextBox: true });
}

function stat(s, { x, y, w, big, label, color = C.accent1 }) {
  card(s, { x, y, w, h: 2.6, name: `stat-${label}` });
  s.addText(big, { x, y: y + 0.25, w, h: 1.3, fontSize: 54, bold: true, color, align: "center", valign: "middle", margin: 0, isTextBox: true });
  txt(s, label, { x: x + 0.15, y: y + 1.65, w: w - 0.3, h: 0.8, align: "center" });
}

// Bottom take-away bar used on every walkthrough slide.
function bar(s, text, fill = C.text2) {
  card(s, { x: M, y: 6.0, w: CW, h: 0.8, fill, name: "message" });
  s.addText(text, { x: M + 0.3, y: 6.0, w: CW - 0.6, h: 0.8, fontSize: 22, bold: true, color: C.background1, valign: "middle", margin: 0, isTextBox: true });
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
  s.addTable(rows, { fontSize: 16, color: HEX.dk1, border: { type: "solid", pt: 0.75, color: "CBD5E1" }, valign: "middle", margin: 0.08, ...opts });
}
const th = (t, extra = {}) => ({ text: t, options: { bold: true, color: HEX.lt1, fill: { color: HEX.dk2 }, ...extra } });
const rh = (t) => th(t, { fill: { color: HEX.accent1 } });

// The five checks of CONTEXT.md §1 = the app's five steps. Used on slides 2, 5–9 and 10.
const STEPS = ["Patient", "Produit", "Protocole", "Vérification", "Traçabilité"];

// ---------- deck ----------
async function build() {
  const S = {
    open: "Ouverture",
    ctx: "1) Contexte et problématique",
    cas: "Cas fil rouge : M. Mongi",
    gen: "2) Généralités",
    art: "3) État de l'art",
    app: "4) Conception",
    bilan: "5) Bilan et perspectives",
    ann: "Annexes",
  };

  // 1 — Titre + plan
  pres.addSection({ title: S.open });
  {
    const s = darkSlide(S.open, "Produits de contraste iodés en scanner cérébral", "Préparer, vérifier et tracer l'injection, sans ralentir", "Bonjour. Notre projet porte sur la gestion des produits de contraste iodés en scanner cérébral, avec un fil conducteur : l'insuffisance rénale aiguë post-contraste. Nous commençons par le problème posé au service. Puis, plutôt que de décrire l'application dans l'abstrait, nous suivons un patient, Monsieur Mongi, du début à la fin. Ensuite nous expliquons pourquoi l'application a répondu ainsi : les généralités, puis l'état de l'art et la conception. Nous terminons en vérifiant, critère par critère, si le problème de départ est résolu. Toutes les captures viennent de l'application, sur des patients synthétiques. Les numéros entre crochets renvoient aux références en fin de présentation.", 45);
    s.addText("Équipe projet INES · Encadrement : Dr DKHIL · Décembre 2026", {
      x: M, y: 6.3, w: 7.4, h: 0.4, fontSize: 16, color: C.background2, margin: 0, isTextBox: true });
    s.addText("Plan", { x: 8.7, y: 1.0, w: 4, h: 0.5, fontSize: 22, bold: true, color: C.background1, margin: 0, isTextBox: true });
    ["Problématique", "Cas Mongi", "Généralités", "État de l'art", "Conception", "Bilan"].forEach((p, i) => {
      const y = 1.65 + i * 0.8;
      s.addShape(pres.shapes.OVAL, { x: 8.7, y, w: 0.55, h: 0.55, fill: { color: C.accent1 }, line: { color: C.accent1 } });
      s.raw(String(i + 1), { x: 8.7, y, w: 0.55, h: 0.55, fontSize: 18, bold: true, color: C.background1, align: "center", valign: "middle", margin: 0, isTextBox: true });
      s.addText(p, { x: 9.45, y, w: 3.5, h: 0.55, fontSize: 20, color: C.background1, valign: "middle", margin: 0, isTextBox: true });
    });
  }

  // ===== 1) Contexte et problématique =====
  pres.addSection({ title: S.ctx });

  // 2 — Les cinq vérifications
  {
    const s = content({
      section: S.ctx, title: "Avant chaque injection : cinq vérifications", keys: ["CIRTACI-REIN-2.4", "DKHIL-2026"], extra: "Cahier des charges du projet",
      notes: "Voici le problème du service. Avant chaque scanner cérébral injecté, l'équipe doit faire cinq vérifications. Le patient : allergies, fonction rénale, traitements. Le produit : basse osmolalité, au moins 350 milligrammes d'iode par millilitre, lot non périmé. Le protocole : volume, débit et calibre du cathéter. La cohérence de l'ensemble, avec des règles de sécurité. Et enfin la traçabilité : ce qui a vraiment été injecté, le lot, et un éventuel incident. Ces vérifications sont répétitives et critiques, et elles se font souvent en urgence, pendant une alerte AVC. Une seule omission peut coûter cher. Retenez ces cinq numéros : ils reviendront à chaque étape de la présentation.",
    });
    const sub = ["Allergie, rein, traitements", "Osmolalité, concentration", "Volume, débit, cathéter", "Règles de sécurité", "Lot, volume, incident"];
    STEPS.forEach((t, i) => {
      const x = M + i * 2.48;
      card(s, { x, y: 1.6, w: 2.3, h: 3.6, name: `verif-${i}` });
      badge(s, x + 0.2, 1.8, i + 1, C.accent1, 0.6);
      txt(s, t, { x: x + 0.2, y: 2.6, w: 2.0, h: 0.6, bold: true, color: C.text2, fontSize: 22 });
      txt(s, sub[i], { x: x + 0.2, y: 3.3, w: 2.0, h: 1.6, fontSize: 18 });
    });
    bar(s, "Répétitif, critique, souvent en urgence", C.accent2);
  }

  // 3 — Problématique et critères
  {
    const s = content({
      section: S.ctx, title: "Problématique", keys: ["DECRET-93-1155"], extra: "CONTEXT.md §1",
      notes: "D'où notre problématique : comment aider l'équipe à préparer, vérifier et tracer chaque injection, sans remplacer le jugement du clinicien, et sans ralentir le parcours ? Nous nous sommes fixé quatre critères de réussite, que nous reprendrons à la fin pour juger le résultat. Un : moins d'oublis dans les vérifications avant l'injection. Deux : des protocoles standardisés dans le service. Trois : une trace automatique, conforme et exploitable en cas d'audit ou d'incident. Quatre : aucun ralentissement du flux de travail, en particulier en urgence. Une contrainte traverse tout le projet : c'est toujours le médecin qui décide et qui signe ; l'outil propose, calcule et signale.",
    });
    card(s, { x: M, y: 1.55, w: CW, h: 1.9, fill: C.text2, name: "question" });
    s.addText("Préparer, vérifier et tracer chaque injection, sans ralentir et sans remplacer le clinicien ?", {
      x: M + 0.4, y: 1.55, w: CW - 0.8, h: 1.9, fontSize: 28, bold: true, color: C.background1, valign: "middle", margin: 0, isTextBox: true });
    ["Moins d'oublis", "Protocoles standardisés", "Trace automatique", "Sans ralentir"].forEach((t, i) => {
      const x = M + i * 3.1;
      card(s, { x, y: 3.9, w: 2.85, h: 1.7, fill: C.accent1, transparency: 88, name: `critere-${i}` });
      s.addText(`C${i + 1}`, { x: x + 0.25, y: 4.0, w: 1.0, h: 0.55, fontSize: 20, bold: true, color: C.accent1, margin: 0, isTextBox: true });
      txt(s, t, { x: x + 0.25, y: 4.6, w: 2.4, h: 0.9, bold: true, color: C.text2, fontSize: 22 });
    });
  }

  // 4 — Le cas fil rouge
  {
    const s = content({
      section: S.ctx, title: "Cas fil rouge : M. Mongi", keys: ["PROJET"], extra: "Cas synthétique tiré du quiz du cours",
      notes: "Pour rendre cela concret, prenons un cas tiré du quiz du cours. Monsieur Mongi a cinquante ans. Il est hypertendu, diabétique sous metformine, et sa créatinine, dosée la veille, donne un débit de filtration estimé de 29. Il doit passer un scanner cérébral injecté en urgence. Deux questions se posent à l'équipe : peut-on injecter ? Et si oui, comment, avec quelles précautions ? Sans outil, il faut se souvenir des seuils, des règles sur la metformine, calculer l'hydratation, et penser au suivi. Nous allons maintenant suivre Monsieur Mongi dans les cinq étapes de l'application, une vérification à la fois.",
    });
    card(s, { x: M, y: 1.55, w: 7.0, h: 4.9, fill: C.background2, name: "patient" });
    txt(s, [
      { text: "50 ans · 82 kg", options: { breakLine: true } },
      { text: "HTA · diabète sous metformine", options: { breakLine: true } },
      { text: "DFGe 29", options: { breakLine: true, bold: true, color: C.accent3 } },
      { text: "Scanner cérébral injecté, en urgence" },
    ], { x: M + 0.4, y: 1.85, w: 6.3, h: 4.3, fontSize: 28, paraSpaceAfter: 14 });
    card(s, { x: 8.0, y: 1.55, w: 4.73, h: 4.9, fill: C.text2, name: "questions" });
    txt(s, [{ text: "Peut-on injecter ?", options: { breakLine: true } }, { text: "Et comment ?" }],
      { x: 8.35, y: 1.55, w: 4.1, h: 4.9, fontSize: 34, bold: true, color: C.background1, valign: "middle", paraSpaceAfter: 24 });
  }

  // ===== Cas fil rouge dans l'application =====
  pres.addSection({ title: S.cas });

  // 5 — Étape 1 Patient
  {
    const s = content({
      section: S.cas, title: "1 · Patient : DFGe 29, un seul vrai facteur", keys: ["CKD-EPI-2021", "CIRTACI-REIN-2.4"], extra: "Capture, cas synthétique Q4",
      notes: "Première étape : le patient. Le médecin saisit l'âge, le sexe, le poids et la créatinine avec sa date. L'application calcule le débit de filtration par CKD-EPI 2021 : 29 millilitres par minute pour 1,73 mètre carré. Elle vérifie aussi que le dosage est encore valide : il date de la veille, chez un patient en contexte aigu, la limite étant de sept jours. En dessous, le profil de risque coche le seul facteur reconnu par le CIRTACI : l'insuffisance rénale chronique, avec un débit sous 30 en voie veineuse. Le diabète, l'hypertension et la metformine apparaissent en grisé : ce sont des motifs de dépistage, pas des facteurs de risque retenus.",
    });
    await shot(s, "Q4_1_patient.png", [66, 835, 1835, 965], { x: M, y: 1.5, w: CW, h: 0.9, alt: "Mongi : CKD-EPI 2021, DFGe 29 mL/min/1,73 m², bande DFGe < 30" });
    await shot(s, "Q4_1_patient_profil_renal.png", [52, 240, 760, 712], { x: M, y: 2.6, w: 5.2, h: 3.3, alt: "Mongi : profil de risque rénal" });
    [["DFGe calculé : 29", C.accent3], ["Dosage valide : 1 j ≤ 7 j", C.accent5], ["Diabète, HTA, metformine : grisés", C.accent6]].forEach(([t, col], i) => {
      card(s, { x: 6.2, y: 2.6 + i * 1.12, w: 6.53, h: 0.95, fill: col, transparency: 88, name: `constat-${i}` });
      txt(s, t, { x: 6.45, y: 2.6 + i * 1.12, w: 6.1, h: 0.95, valign: "middle", bold: true, color: col, fontSize: 22 });
    });
    bar(s, "Seul facteur reconnu : insuffisance rénale chronique");
  }

  // 6 — Étape 2 Produit
  {
    const s = content({
      section: S.cas, title: "2 · Produit : basse osmolalité, 350 mg I/mL", keys: ["CIRTACI-REIN-2.4", "DKHIL-2026", "PCT-ANMPS"], extra: "Capture, cas synthétique Q4",
      notes: "Deuxième étape : le produit. L'application présente le catalogue des produits enregistrés en Tunisie, avec la molécule, la concentration, l'osmolalité, le lot et la date de péremption. Pour Monsieur Mongi, l'Omnipaque 350 est retenu : de l'iohexol, de basse osmolalité, à 350 milligrammes d'iode par millilitre, ce qu'exigent les protocoles cérébraux. Le catalogue ne contient que des produits de basse osmolalité ou iso-osmolaires : le CIRTACI rappelle que la haute osmolalité n'est plus utilisée, et la règle la bloquerait. Le groupe de molécules est affiché, car il sert pour les allergies croisées. Le lot choisi est repris automatiquement dans la traçabilité, ce qui évite une ressaisie à la fin.",
    });
    await shot(s, "Q4_2_produit.png", [36, 265, 1435, 765], { x: M, y: 1.5, w: CW, h: 4.3, alt: "Mongi : catalogue produits, Omnipaque 350 sélectionné" });
    bar(s, "Omnipaque 350 : basse osmolalité, lot repris");
  }

  // 7 — Étape 3 Protocole
  {
    const s = content({
      section: S.cas, title: "3 · Protocole : dose et hydratation calculées", keys: ["NEURO-FICHES", "CIRTACI-REIN-2.4"], extra: "Capture, cas Q4 · * débit fiche 17 : choix du projet",
      notes: "Troisième étape : le protocole. Pour un scanner cérébral injecté, la fiche 17 propose 50 à 80 millilitres sur un cathéter 20 G ; l'application préremplit 60 millilitres à 2,5 millilitres par seconde. Ce débit n'est pas chiffré dans la fiche : c'est un choix du projet, signalé comme tel. L'application calcule ensuite, en temps réel, la dose d'iode, 21 grammes, et la durée d'injection, 24 secondes. Surtout, comme le débit de filtration est sous 30, elle calcule l'hydratation intraveineuse recommandée par le CIRTACI, 7 à 15 millilitres par kilo, soit 574 à 1 230 millilitres pour ses 82 kilos. Aucun calcul n'est laissé à la mémoire de l'équipe.",
    });
    [["60 mL", "Volume"], ["2,5 mL/s*", "Débit"], ["20 G", "Cathéter"]].forEach(([v, l], i) => {
      const x = M + i * 4.17;
      card(s, { x, y: 1.5, w: 3.8, h: 1.35, name: `param-${i}` });
      s.addText(v, { x, y: 1.55, w: 3.8, h: 0.8, fontSize: 32, bold: true, color: C.accent1, align: "center", valign: "middle", margin: 0, isTextBox: true });
      txt(s, l, { x, y: 2.3, w: 3.8, h: 0.5, align: "center", fontSize: 18 });
    });
    await shot(s, "Q4_3_protocole.png", [38, 840, 1060, 1040], { x: M, y: 3.1, w: CW, h: 2.7, alt: "Mongi : résumé calculé — 21 g d'iode, 24 s, hydratation 574–1230 mL" });
    bar(s, "Hydratation IV : 574–1 230 mL pour 82 kg");
  }

  // 8 — Étape 4 Vérification
  {
    const s = content({
      section: S.cas, title: "4 · Vérification : deux avertissements motivés", keys: ["CIRTACI-REIN-2.4", "DECRET-93-1155"], extra: "Capture, cas synthétique Q4",
      notes: "Quatrième étape : la vérification. Le moteur croise le patient, le produit et le protocole, et classe chaque alerte en trois niveaux. Ici, aucune alerte bloquante : l'insuffisance rénale n'est pas une contre-indication formelle. Deux avertissements : le risque d'IRA post-contraste, qui demande de valider le bénéfice et le risque et de prescrire l'hydratation, et l'arrêt de la metformine pendant 48 heures. Le médecin ne peut signer qu'après avoir motivé chaque avertissement par écrit : son nom et son motif sont enregistrés, comme l'exige le code de déontologie. Deux informations complètent : programmer une créatinine de contrôle, et discuter d'une acquisition à basse tension.",
    });
    await shot(s, "Q4_4_verification_derogation.png", [38, 248, 1880, 778], { x: M, y: 1.5, w: CW, h: 4.35, alt: "Mongi : 0 bloquante, 2 avertissements acquittés avec motif, 2 informations" });
    bar(s, "Aucun blocage : le médecin motive, puis signe");
  }

  // 9 — Étape 5 Traçabilité
  {
    const s = content({
      section: S.cas, title: "5 · Traçabilité : plan de prévention et suivi", keys: ["CIRTACI-REIN-2.4", "ACR-NKF-2020"], extra: "Capture, cas synthétique Q4",
      notes: "Cinquième étape : la traçabilité. Une fois la prescription signée, l'application affiche le plan de prévention, chaque ligne avec sa source : hydratation, pas de prémédication, arrêt de la metformine 48 heures, délai de 48 heures avant une nouvelle injection, et créatinine de contrôle à 48 ou 72 heures. Le technicien enregistre le lot et le volume réellement injecté ; sans eux, le dossier ne peut pas être clos. Quand la créatinine de contrôle arrive, elle est saisie ici. Si elle a monté selon KDIGO, l'application parle d'IRA associée au contraste, causalité non établie, et prépare la déclaration de pharmacovigilance. Le suivi n'est plus oublié.",
    });
    await shot(s, "Q4_5_tracabilite.png", [44, 290, 1745, 640], { x: M, y: 1.5, w: CW, h: 4.35, alt: "Mongi : plan de prévention sourcé et créatinine de contrôle à programmer" });
    bar(s, "Lot, volume et contrôle à 48–72 h : tracés");
  }

  // 10 — Réponse
  {
    const s = content({
      section: S.cas, title: "Réponse : oui, avec précautions", cap: 35, keys: ["CIRTACI-REIN-2.4"], extra: "Cas synthétique Q4",
      notes: "Voici donc la réponse pour Monsieur Mongi : l'injection est possible, avec précautions. Reprenons les cinq vérifications. Le patient : une insuffisance rénale chronique, débit 29. Le produit : Omnipaque 350, basse osmolalité. Le protocole : 21 grammes d'iode, avec une hydratation calculée. La vérification : deux avertissements, motivés et signés par le médecin. La traçabilité : lot, volume, et créatinine de contrôle programmée. Le plan tient en une ligne : hydratation intraveineuse, arrêt de la metformine 48 heures, créatinine à 48 ou 72 heures. C'est la réponse attendue par le quiz. Voyons maintenant pourquoi l'application a répondu ainsi.",
    });
    const res = ["IRC, DFGe 29", "Omnipaque 350", "21 g", "2 alertes motivées", "Contrôle programmé"];
    STEPS.forEach((t, i) => {
      const y = 1.5 + i * 0.86;
      badge(s, M, y + 0.05, i + 1, C.accent1, 0.6);
      s.addText(t, { x: M + 0.8, y, w: 2.4, h: 0.7, fontSize: 20, bold: true, color: C.text2, valign: "middle", margin: 0, isTextBox: true });
      s.addText(res[i], { x: M + 3.2, y, w: 3.2, h: 0.7, fontSize: 20, color: C.text1, valign: "middle", margin: 0, isTextBox: true });
      s.raw("✔", { x: M + 6.3, y, w: 0.5, h: 0.7, fontSize: 24, bold: true, color: C.accent5, valign: "middle", margin: 0, isTextBox: true });
    });
    card(s, { x: 7.7, y: 1.5, w: 5.03, h: 4.2, fill: C.text2, name: "plan" });
    txt(s, ["Hydratation IV", "Metformine : arrêt 48 h", "Créatinine à 48–72 h"].map((t, i, a) => ({ text: t, options: { bullet: true, breakLine: i < a.length - 1 } })),
      { x: 8.0, y: 1.8, w: 4.5, h: 3.6, fontSize: 24, bold: true, color: C.background1, valign: "middle", paraSpaceAfter: 18 });
  }

  // ===== 2) Généralités : pourquoi ces réponses =====
  pres.addSection({ title: S.gen });

  // 11 — Biophysique
  {
    const s = content({
      section: S.gen, title: "Pourquoi l'iode : il arrête les rayons X", keys: ["CIRTACI-REIN-2.4", "DKHIL-2026", "NEURO-FICHES"], extra: "Constantes physiques de l'iode",
      notes: "Pourquoi ces réponses ? Commençons par le produit. Les produits de contraste iodés doivent leur effet à l'atome d'iode, de numéro atomique 53. Son seuil d'absorption K se situe à 33,2 kiloélectronvolts : quand l'énergie des photons se rapproche de ce seuil, l'effet photoélectrique augmente, et l'atténuation aussi. Le sang chargé en iode apparaît plus dense au scanner. C'est pourquoi les protocoles cérébraux demandent au moins 350 milligrammes d'iode par millilitre, et pourquoi la basse tension permet de réduire la dose. Les produits de haute osmolalité ne sont plus utilisés, comme le rappelle le CIRTACI : c'est pourquoi le catalogue n'en contient pas.",
    });
    stat(s, { x: M, y: 1.6, w: 3.8, big: "Z = 53", label: "Numéro atomique" });
    stat(s, { x: M + 4.17, y: 1.6, w: 3.8, big: "33,2 keV", label: "Seuil K" });
    stat(s, { x: M + 8.33, y: 1.6, w: 3.8, big: "≥ 350", label: "mg I/mL en neuro" });
    card(s, { x: M, y: 4.65, w: CW, h: 1.0, fill: C.accent1, transparency: 85, name: "osmolalite" });
    txt(s, "Basse osmolalité ou iso-osmolaire uniquement", { x: M + 0.3, y: 4.65, w: CW - 0.6, h: 1.0, valign: "middle", bold: true, color: C.text2, fontSize: 22 });
  }

  // 12 — Définition
  {
    const s = content({
      section: S.gen, title: "Le risque pour Mongi : l'IRA post-contraste", keys: ["KDIGO-KHWAJA-2012", "CIRTACI-REIN-2.4", "ACR-NKF-2020"],
      notes: "Le risque que l'on cherche à prévenir chez Monsieur Mongi est l'insuffisance rénale aiguë post-contraste. Elle reprend la définition KDIGO 2012 : une hausse de la créatininémie d'au moins 26,5 micromoles par litre, ou d'au moins une fois et demie la valeur de base, dans les 48 à 72 heures après l'injection. C'est exactement ce que la créatinine de contrôle vérifie. Les termes comptent. IRA post-contraste est le terme général. Le consensus ACR et NKF distingue l'IRA associée au contraste, simplement coïncidente, de l'IRA réellement induite, devenue rare. D'où la mention causalité non établie dans l'application. Le CIRTACI décrit un mécanisme ischémique et une toxicité cellulaire directe.",
    });
    card(s, { x: M, y: 1.6, w: CW, h: 2.2, fill: C.text2, name: "definition" });
    s.addText("+26,5 µmol/L ou ×1,5", { x: M, y: 1.75, w: CW, h: 1.2, fontSize: 54, bold: true, color: C.background1, align: "center", valign: "middle", margin: 0, isTextBox: true });
    txt(s, "en 48–72 h", { x: M, y: 2.95, w: CW, h: 0.7, align: "center", color: C.background2, fontSize: 26 });
    [["IRA-PC", "terme général"], ["CA-AKI", "associée"], ["CI-AKI", "induite, rare"]].forEach(([a, b], i) => {
      const x = M + i * 4.17;
      card(s, { x, y: 4.2, w: 3.8, h: 1.6, name: a });
      txt(s, a, { x: x + 0.25, y: 4.35, w: 3.3, h: 0.6, bold: true, color: C.accent1, fontSize: 26 });
      txt(s, b, { x: x + 0.25, y: 5.0, w: 3.3, h: 0.6 });
    });
  }

  // 13 — Facteurs de risque
  {
    const s = content({
      section: S.gen, title: "Pourquoi l'IRC compte, et pas le diabète", keys: ["CIRTACI-REIN-2.4", "ESUR-PCAKI-1", "ACR-NKF-2020"],
      notes: "Pourquoi l'application a-t-elle coché l'insuffisance rénale chronique, mais grisé le diabète de Monsieur Mongi ? Parce que le CIRTACI retient peu de facteurs de risque. Côté patient : l'insuffisance rénale chronique, une insuffisance rénale aiguë connue ou suspectée, et la déshydratation marquée. Côté procédure : l'injection intra-artérielle de premier passage à forte dose, et les injections répétées dans les 48 à 72 heures. Le diabète, l'âge et la metformine ne sont pas des facteurs indépendants : ils ne comptent qu'associés à une insuffisance rénale. Ils restent des questions de dépistage. L'ESUR et l'ACR soulignent d'ailleurs que le risque a longtemps été surestimé, faute de groupes contrôles.",
    });
    card(s, { x: M, y: 1.55, w: 6.6, h: 4.95, fill: C.accent2, transparency: 90, name: "reconnus" });
    txt(s, "Reconnus", { x: M + 0.3, y: 1.75, w: 6, h: 0.6, bold: true, color: C.accent2, fontSize: 26 });
    txt(s, [
      { text: "IRC ← Mongi", options: { bullet: true, breakLine: true, bold: true } },
      ...["IRA", "Déshydratation", "IA 1er passage", "Injections répétées"].map((t, i, a) => ({ text: t, options: { bullet: true, breakLine: i < a.length - 1 } })),
    ], { x: M + 0.3, y: 2.45, w: 6, h: 3.8, fontSize: 24, paraSpaceAfter: 8 });
    card(s, { x: 7.53, y: 1.55, w: 5.2, h: 4.95, fill: C.accent6, transparency: 88, name: "non-independants" });
    txt(s, "Non indépendants", { x: 7.83, y: 1.75, w: 4.6, h: 0.6, bold: true, color: C.accent6, fontSize: 26 });
    txt(s, ["Diabète", "Âge", "Metformine"].map((t, i, a) => ({ text: t, options: { bullet: true, breakLine: i < a.length - 1 } })),
      { x: 7.83, y: 2.45, w: 4.6, h: 3.8, fontSize: 24, color: C.accent6, paraSpaceAfter: 8 });
  }

  // 14 — Recommandations
  {
    const s = content({
      section: S.gen, title: "Seuil 30 : consensus", cap: 35, // table
      keys: ["CIRTACI-REIN-2.4", "ESUR-PCAKI-2", "ACR-NKF-2020"], extra: "« — » : non traité dans le texte consulté",
      notes: "Le seuil de 30 n'est pas un choix arbitraire : les trois textes de référence convergent. En voie veineuse, le risque commence sous un débit de 30, ou en cas d'insuffisance rénale aiguë, pour le CIRTACI, l'ESUR et le consensus ACR et NKF, ce dernier laissant la prophylaxie au cas par cas entre 30 et 44. Pour l'hydratation, le CIRTACI propose 7 à 15 millilitres par kilo, à répartir avant, pendant et après, l'ESUR des débits horaires ; le CIRTACI et l'ESUR ne recommandent pas l'hydratation orale seule. La metformine est arrêtée sous 30, 48 heures selon le CIRTACI. Monsieur Mongi, à 29, est donc juste sous le seuil.",
    });
    const cell = (t) => ({ text: t, options: { fontSize: 22, align: "center" } });
    table(s, [
      [th(""), th("CIRTACI", { align: "center" }), th("ESUR", { align: "center" }), th("ACR–NKF", { align: "center" })],
      [rh("Seuil IV"), cell("< 30 ou IRA"), cell("< 30 ou IRA"), cell("< 30 ou IRA")],
      [rh("Hydratation IV"), cell("7–15 mL/kg"), cell("1 mL/kg/h"), cell("Sérum salé")],
      [rh("Metformine"), cell("Arrêt 48 h"), cell("Arrêt"), cell("—")],
    ], { x: M, y: 1.6, w: CW, colW: [2.53, 3.2, 3.2, 3.2], rowH: [0.7, 1.15, 1.15, 1.15], fontSize: 20 });
  }

  // 15 — Algorithme appliqué à Mongi
  {
    const s = content({
      section: S.gen, title: "L'algorithme, appliqué à Mongi", cap: 45, // diagram
      keys: ["CIRTACI-REIN-2.4", "KDIGO-KHWAJA-2012", "CKD-EPI-2021", "SCHWARTZ-2009"],
      notes: "Voici l'algorithme du moteur, avec en couleur le chemin de Monsieur Mongi. La créatinine est disponible. Le dosage est récent : un jour, sous la limite de sept jours en contexte aigu ; sinon, trois mois chez un patient stable. Pas d'IRA en cours sur l'historique, selon KDIGO. Pas de dialyse. Débit inférieur à 30 : avertissement, avec hydratation, arrêt de la metformine et contrôle à 48 ou 72 heures. Le débit est estimé par CKD-EPI chez l'adulte et Schwartz chez l'enfant ; le CIRTACI ne précise pas la version de CKD-EPI, et la version 2021 est un choix du projet. Aucune branche ne bloque : l'insuffisance rénale n'est pas une contre-indication formelle.",
    });
    const rows = [
      ["Créatinine ?", "Non", "Urgence : examiner, doser après", C.accent4, "oui"],
      ["Dosage récent ?", "Non", "Recontrôler", C.accent3, "oui"],
      ["IRA en cours ?", "Oui", "DFGe non fiable", C.accent3, "non"],
      ["Dialyse ?", "Oui", "Pas d'hydratation", C.accent4, "non"],
      ["DFGe < 30 ?", "Oui", "Hydratation · metformine · contrôle 48–72 h", C.accent3, "oui"],
    ];
    rows.forEach(([q, ans, out, col], i) => {
      const y = 1.45 + i * 0.98;
      const mongiHere = i === 4;
      s.addShape(pres.shapes.FLOWCHART_DECISION, { x: M, y, w: 4.0, h: 0.8, fill: { color: C.accent1, transparency: 75 }, line: { color: HEX.accent1, width: 2 } });
      s.addText(q, { x: M + 0.3, y, w: 3.4, h: 0.8, fontSize: 18, bold: true, color: C.text2, align: "center", valign: "middle", margin: 0, isTextBox: true });
      s.addShape(pres.shapes.LINE, { x: M + 4.0, y: y + 0.4, w: 1.0, h: 0, line: { color: mongiHere ? HEX.accent1 : HEX.accent6, width: mongiHere ? 3 : 1.25, endArrowType: "triangle" } });
      s.addText(ans, { x: M + 4.05, y: y + 0.02, w: 0.9, h: 0.35, fontSize: 16, bold: true, color: C.text2, align: "center", margin: 0, isTextBox: true });
      card(s, { x: M + 5.05, y: y + 0.05, w: 7.08, h: 0.7, fill: col, transparency: mongiHere ? 70 : 90, name: `sortie-${i}`, line: mongiHere ? HEX.accent1 : undefined });
      s.addText(out, { x: M + 5.25, y: y + 0.05, w: 6.8, h: 0.7, fontSize: 20, color: col, bold: true, valign: "middle", margin: 0, isTextBox: true });
      if (i < 4) s.addShape(pres.shapes.LINE, { x: M + 2.0, y: y + 0.8, w: 0, h: 0.18, line: { color: HEX.accent1, width: 3, endArrowType: "triangle" } });
    });
    s.addText("Chemin de Mongi en surbrillance · jamais bloquant", { x: M, y: 6.35, w: 7.5, h: 0.45, fontSize: 18, bold: true, color: C.accent1, margin: 0, isTextBox: true });
    [["Avertissement", C.accent3], ["Information", C.accent4]].forEach(([t, col], i) => {
      const x = 8.3 + i * 2.25;
      s.addShape(pres.shapes.OVAL, { x, y: 6.45, w: 0.25, h: 0.25, fill: { color: col }, line: { color: col } });
      s.addText(t, { x: x + 0.35, y: 6.35, w: 1.9, h: 0.45, fontSize: 16, color: col, bold: true, margin: 0, isTextBox: true });
    });
  }

  // 16 — Protocoles
  {
    const s = content({
      section: S.gen, title: "Protocoles cérébraux : voie IV", cap: 45, // table
      keys: ["DKHIL-2026", "NEURO-FICHES"], extra: "* débit fiche 17 : choix du projet · fiches 17–21 en annexe",
      notes: "Les protocoles préréglés viennent des consignes du Docteur DKHIL et des fiches de neuro-imagerie. En scanner, l'injection est toujours veineuse ; la voie artérielle concerne l'angiographie conventionnelle, hors de notre périmètre. En urgence AVC, la chaîne enchaîne l'angioscanner des troncs supra-aortiques, 80 millilitres à 3 millilitres par seconde sur un 18 G, puis la perfusion, 50 millilitres à 5 millilitres par seconde sur un 16 G. Le scanner cérébral de Monsieur Mongi suit la fiche 17, dont le débit n'est pas chiffré. Pour chaque protocole, l'application connaît des bornes de volume, de débit et de calibre : en dehors, l'alerte est bloquante. C'est ce qui standardise les pratiques.",
    });
    const cell = (t) => ({ text: t, options: { fontSize: 20, align: "center" } });
    const hl = (t) => ({ text: t, options: { fontSize: 20, align: "center", bold: true, fill: { color: "E0F2F1" } } });
    table(s, [
      [th(""), th("Angioscanner TSA", { align: "center" }), th("Perfusion", { align: "center" }), th("Cérébral (Mongi)", { align: "center", fill: { color: HEX.accent1 } })],
      [rh("Volume"), cell("80 mL"), cell("50 mL"), hl("60 mL")],
      [rh("Débit"), cell("3 mL/s"), cell("5 mL/s"), hl("2,5 mL/s*")],
      [rh("Cathéter"), cell("18 G"), cell("16 G"), hl("20 G")],
      [rh("Iode"), cell("28 g"), cell("17,5 g"), hl("21 g")],
    ], { x: M, y: 1.55, w: CW, colW: [2.53, 3.2, 3.2, 3.2], rowH: [0.7, 0.92, 0.92, 0.92, 0.92], fontSize: 20 });
  }

  // ===== 3) État de l'art =====
  pres.addSection({ title: S.art });
  {
    const s = content({
      section: S.art, title: "Aucun outil recensé ne couvre ce parcours", cap: 35, // table
      keys: ["VENDOR-GUERBET-CC", "VENDOR-BAYER-P3T", "CONTRAST-RISK-2022", "KR-EALERT-2023", "CIRTACI-REIN-2.4"],
      extra: "? : non documenté dans les sources consultées",
      notes: "Un outil existant aurait-il suffi pour Monsieur Mongi ? Nous avons recensé trois familles. Les logiciels des fabricants d'injecteurs : Contrast and Care de Guerbet collecte les données d'injection, alerte sur un débit de filtration bas et trace les lots ; Certegra P3T de Bayer personnalise le dosage, mais pas en neuro. Ils sont liés au matériel du fabricant. Les alertes dans le dossier informatisé : l'essai Contrast RISK en cardiologie interventionnelle, et l'alerte coréenne en scanner ambulatoire, qui a amélioré la détection sans changer le pronostic. Enfin les guides et calculateurs, hors du flux de travail. Un point d'interrogation signifie non documenté, pas absent. Aucun ne couvre les cinq étapes.",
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
    ], { x: M, y: 1.55, w: CW, colW: [4.13, 2.0, 2.0, 2.0, 2.0], rowH: 0.68, fontSize: 20 });
  }

  // ===== 4) Conception =====
  pres.addSection({ title: S.app });

  // 18 — Architecture
  {
    const s = content({
      section: S.app, title: "Trois couches, des règles hors du code", keys: ["PROJET"], extra: "Dépôt du projet (app/) · HL7 FHIR R4",
      notes: "Comment l'application est-elle construite ? En trois couches. En haut, l'interface, qui suit exactement les cinq vérifications du service : patient, produit, protocole, vérification et traçabilité. Au milieu, le cœur métier, écrit en C++20 : le moteur de 44 règles, le module rénal qui calcule le débit de filtration, détecte une IRA en cours et construit le plan de prévention, et les calculs de dose. Les textes, niveaux et sources des règles sont dans des fichiers séparés du code, pour être relus par des cliniciens. En bas, une base SQLite avec un journal d'audit chaîné par empreintes SHA-256, et des exports normalisés : FHIR R4 et fiche de pharmacovigilance.",
    });
    const layers = [
      ["Interface", STEPS, C.accent1],
      ["Cœur métier", ["44 règles (JSON)", "Module rénal", "Calculs"], C.text2],
      ["Données", ["SQLite + audit", "FHIR R4", "CNPV"], C.accent6],
    ];
    layers.forEach(([name, boxes, col], i) => {
      const y = 1.55 + i * 1.7;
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

  // 19 — Provenance
  {
    const s = content({
      section: S.app, title: "Chaque alerte cite sa source", keys: ["CIRTACI-REIN-2.4"], extra: "Capture « Pourquoi ? », règle R-MED-01 (cas Q4)",
      notes: "Un médecin ne suit une alerte que s'il la comprend. Chaque alerte de l'application a donc un bouton Pourquoi. Pour l'arrêt de la metformine de Monsieur Mongi, il ouvre cette fenêtre : la raison de la règle, sa source exacte, ici la fiche CIRTACI version 2.4, la section concernée, la version de la règle et sa date de dernière revue. Les 44 règles sont décrites de la même façon, dans un fichier séparé du code. Une règle dont la source n'a pas pu être vérifiée est marquée à vérifier, à l'écran comme dans nos documents. Ce n'est pas un score de risque : nous avons refusé d'en inventer un.",
    });
    await shot(s, "Q4_pourquoi_R-MED-01.png", [0, 70, 960, 480], { x: M, y: 1.55, w: 7.2, h: 4.3, alt: "Fenêtre Pourquoi de la règle R-MED-01 : source CIRTACI V2.4, version, date de revue" });
    ["Raison", "Source et section", "Version et date de revue"].forEach((t, i) => {
      card(s, { x: 8.2, y: 1.55 + i * 1.5, w: 4.53, h: 1.25, name: `prov-${i}` });
      txt(s, t, { x: 8.45, y: 1.55 + i * 1.5, w: 4.1, h: 1.25, valign: "middle", bold: true, color: C.text2, fontSize: 22 });
    });
    bar(s, "44 règles sourcées, aucun score inventé");
  }

  // 20 — Au-delà de Mongi
  {
    const s = content({
      section: S.app, title: "Au-delà de Mongi : trois autres situations", cap: 35, keys: ["KDIGO-KHWAJA-2012", "LERONDEAU-2016", "CIRTACI-REIN-2.4"], extra: "Cas synthétiques N3, Q8, N1 · captures en annexe",
      notes: "Le cas de Monsieur Mongi ne montre qu'un niveau d'alerte. Trois autres cas complètent le tableau. Cas N3 : un patient hospitalisé dont la créatinine passe de 80 à 140 micromoles par litre en 36 heures ; l'application détecte une IRA en cours selon KDIGO et prévient que le débit estimé n'est pas fiable. Cas Q8 : un patient allergique à l'Omnipaque, à qui l'on propose du Mediscan ; c'est la même molécule, l'iohexol, et l'alerte est bloquante. Cas N1 : une alerte AVC sans créatinine disponible ; l'examen n'attend pas, une simple information programme le dosage après. Les captures de ces cas sont en annexe.",
    });
    [["Avertissement", "IRA en cours", "Créatinine 80 → 140 en 36 h", C.accent3],
     ["Bloquante", "Allergie", "Mediscan = Omnipaque = iohexol", C.accent2],
     ["Information", "Code AVC", "Sans créatinine : examen sans attente", C.accent4]].forEach(([lvl, h, b, col], i) => {
      const x = M + i * 4.17;
      card(s, { x, y: 1.55, w: 3.8, h: 4.95, fill: col, transparency: 88, name: `cas-${i}` });
      s.addText(lvl, { x: x + 0.25, y: 1.8, w: 3.3, h: 0.5, fontSize: 18, bold: true, color: col, margin: 0, isTextBox: true });
      txt(s, h, { x: x + 0.25, y: 2.45, w: 3.3, h: 0.7, bold: true, color: C.text2, fontSize: 26 });
      txt(s, b, { x: x + 0.25, y: 3.3, w: 3.3, h: 2.0, fontSize: 22 });
    });
  }

  // 21 — Validation
  {
    const s = content({
      section: S.app, title: "19 cas tests, 0 contre-indication manquée", keys: ["PROJET"], extra: "docs/VALIDATION_REPORT.md · détail par cas en annexe",
      notes: "Monsieur Mongi n'est qu'un des 19 cas tests de l'application : les dix cas du quiz, plus une variante, et huit cas de neuro-imagerie. Chaque cas est un fichier, rejoué automatiquement à chaque compilation. Le critère reprend la notation asymétrique du quiz, où manquer une contre-indication coûte deux points. Résultat : 19 verdicts sur 19 identiques à l'attendu, et aucune contre-indication manquée. Le détail est en annexe. Il faut être honnête sur la portée de ce chiffre : les cas, les réponses attendues et le code ont été écrits par la même équipe. C'est une vérification de cohérence interne, pas une validation clinique.",
    });
    stat(s, { x: M, y: 1.6, w: 5.9, big: "19/19", label: "Verdicts conformes" });
    stat(s, { x: M + 6.23, y: 1.6, w: 5.9, big: "0", label: "Contre-indication manquée", color: C.accent5 });
    card(s, { x: M, y: 4.65, w: CW, h: 1.0, fill: C.accent3, transparency: 88, name: "limite" });
    txt(s, "Cohérence interne, pas validation clinique", { x: M + 0.3, y: 4.65, w: CW - 0.6, h: 1.0, valign: "middle", bold: true, color: C.accent3, fontSize: 22 });
  }

  // ===== 5) Bilan et perspectives =====
  pres.addSection({ title: S.bilan });

  // 22 — Bilan
  {
    const s = content({
      section: S.bilan, title: "Le problème est-il résolu ?", cap: 45, // table
      keys: ["DECRET-93-1155", "PROJET"], extra: "Critères de CONTEXT.md §1 · ⧗ : non encore mesuré",
      notes: "Revenons aux quatre critères du début. Moins d'oublis : les cinq vérifications sont guidées et 44 règles tournent à chaque examen ; sur nos 19 cas, aucune contre-indication manquée, avec la réserve d'une validation interne. Protocoles standardisés : les protocoles sont préréglés, avec des bornes de volume, de débit et de calibre. Trace automatique : le lot, le volume et la signature sont obligatoires, le journal est infalsifiable, et les exports FHIR et pharmacovigilance sont prêts. Sans ralentir : la voie rapide Code AVC n'ajoute aucun champ obligatoire, mais le temps réel n'a pas encore été mesuré. Enfin, le médecin décide toujours : il motive et signe.",
    });
    const ok = { text: "✔", options: { color: HEX.accent5, bold: true, align: "center", fontSize: 24 } };
    const wait = { text: "⧗", options: { color: HEX.accent3, bold: true, align: "center", fontSize: 24 } };
    table(s, [
      [th("Critère"), th("Réponse de l'application"), th("", { align: "center" })],
      [{ text: "C1 Moins d'oublis", options: { bold: true } }, "5 étapes guidées, 44 règles", ok],
      [{ text: "C2 Protocoles standardisés", options: { bold: true } }, "Préréglages bornés", ok],
      [{ text: "C3 Trace automatique", options: { bold: true } }, "Lot, volume, signature, audit", ok],
      [{ text: "C4 Sans ralentir", options: { bold: true } }, "Code AVC : 0 champ ajouté", wait],
      [{ text: "Le clinicien décide", options: { bold: true } }, "Motif et signature", ok],
    ], { x: M, y: 1.5, w: CW, colW: [4.4, 6.33, 1.4], rowH: 0.8, fontSize: 20 });
  }

  // 23 — Perspectives + conclusion
  {
    const s = content({
      section: S.bilan, title: "Perspectives et conclusion", keys: ["PCT-ANMPS"],
      notes: "Pour la suite, quatre chantiers. D'abord mesurer le quatrième critère : une étude prospective au service, avec des médecins et des manipulateurs, chronométrée sur des cas Code AVC. Ensuite recevoir la créatinine directement du laboratoire par message HL7, sans ressaisie. Puis exprimer les règles en langage standard, CQL et FHIR Clinical Reasoning, pour qu'elles soient partagées et relues. Enfin, faire évaluer l'outil par l'ANMPS avant tout usage clinique. Pour conclure, trois messages. Le risque rénal se gère par des règles simples et sourcées. Détecter et suivre comptent autant que prévenir. Et l'outil informe, mais c'est le clinicien qui décide.",
    });
    txt(s, ["Étude prospective (C4)", "Créatinine du labo", "Règles CQL / FHIR", "Évaluation ANMPS"].map((t, i, a) => ({ text: t, options: { bullet: true, breakLine: i < a.length - 1 } })),
      { x: M, y: 1.7, w: 5.8, h: 4.6, fontSize: 24, paraSpaceAfter: 14 });
    ["Règles simples et sourcées", "Détecter et suivre", "Le clinicien décide"].forEach((m, i) => {
      const y = 1.55 + i * 1.65;
      card(s, { x: 6.8, y, w: 5.93, h: 1.45, fill: C.text2, name: `message-${i}` });
      badge(s, 7.05, y + 0.45, i + 1, C.accent1);
      txt(s, m, { x: 7.8, y: y + 0.1, w: 4.8, h: 1.25, valign: "middle", bold: true, color: C.background1, fontSize: 24 });
    });
  }

  // 24 — Questions
  darkSlide(S.bilan, "Merci. Questions ?", "Annexes et références à la suite", "Merci de votre attention. Nous sommes prêts pour vos questions. En annexe se trouvent les éléments de détail que nous n'avons pas présentés : la liste des règles du volet rénal avec leurs sources, les équations implémentées, les fiches de protocole complètes, les résultats cas par cas de la validation, les captures des trois autres situations, un glossaire, puis les références numérotées. Si une question porte sur une règle précise, nous pouvons aussi ouvrir l'application sur le cas de Monsieur Mongi et afficher la fenêtre Pourquoi de la règle concernée, avec sa source, sa version et sa date de revue.", 15);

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
      notes: "Cette annexe détaille les fiches de neuro-imagerie 17 à 21 utilisées comme protocoles secondaires, à côté des deux protocoles du Code AVC. Le scanner cérébral de la fiche 17, celui de Monsieur Mongi, utilise un cathéter 20 G ; son débit n'est pas chiffré dans la fiche, et la plage de 2 à 3 millilitres par seconde est un choix du projet, signalé par un astérisque. Les angioscanners artériel et veineux des fiches 18 et 19 utilisent 60 à 80 millilitres à 3 à 4 millilitres par seconde, avec un déclenchement sur seuil de densité. La fiche 21 décrit l'angioscanner de mort encéphalique à 2 millilitres par kilo.",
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
      notes: "Cette annexe donne le résultat cas par cas des 19 vignettes : les dix cas du quiz, dont Monsieur Mongi sous le numéro Q4, une variante du cas 8, et huit cas de neuro-imagerie synthétiques. Pour chaque cas, le verdict attendu est fixé dans le fichier du cas, puis comparé au verdict obtenu par le moteur. Les trois verdicts possibles sont : injection possible, possible avec précautions, ou contre-indiquée. Tous concordent. Le rapport de validation du dépôt détaille les observations, par exemple les règles supplémentaires déclenchées sans changer le verdict. Rappel : il s'agit d'une vérification de cohérence interne, pas d'une validation clinique.",
    });
    const res = fs.readFileSync(path.join(ROOT, "app/build/vignette_results.md"), "utf8").split("\n")
      .filter((l) => /^\| [QN]\d/.test(l)).map((l) => l.split("|").map((c) => c.trim()));
    const label = { POSSIBLE: ["Possible", HEX.accent5], PRECAUTIONS: ["Précautions", HEX.accent3], CONTRE_INDIQUE: ["Contre-indiqué", HEX.accent2] };
    const v = (k) => ({ text: label[k][0], options: { color: label[k][1], bold: true } });
    const rows = res.map((r) => [r[1] === "Q4" ? { text: "Q4 (Mongi)", options: { bold: true } } : r[1], v(r[2]), v(r[3])]);
    const hdr = [th("Cas"), th("Attendu"), th("Obtenu")];
    table(s, [hdr, ...rows.slice(0, 10)], { x: M, y: 1.5, w: 5.9, colW: [1.5, 2.2, 2.2], rowH: 0.45, fontSize: 14 });
    table(s, [hdr, ...rows.slice(10)], { x: M + 6.23, y: 1.5, w: 5.9, colW: [1.5, 2.2, 2.2], rowH: 0.45, fontSize: 14 });
  }

  // E — Cas N3 (IRA en cours)
  {
    const s = annex({
      title: "Annexe E — Cas N3 : IRA en cours détectée", keys: ["KDIGO-KHWAJA-2012", "CHEN-KGFR-2013", "CIRTACI-REIN-2.4"], extra: "Capture, cas synthétique N3",
      notes: "Voici l'étape Patient sur le cas N3, un patient hospitalisé dont la créatinine passe de 80 à 140 micromoles par litre en 36 heures. L'application lit l'historique, reconnaît une insuffisance rénale aiguë de stade 1 selon KDIGO, et l'écrit en rouge : le débit de filtration estimé n'est pas fiable, car la créatinine n'est pas stable. Elle affiche à titre d'information un débit cinétique selon Chen, avec son hypothèse de calcul. En dessous, le profil de risque coche l'IRA connue ou suspectée, et la fenêtre Pourquoi de la règle R-REN-12 donne sa source, la synthèse KDIGO publiée par Khwaja en 2012.",
    });
    await shot(s, "N3_1_patient_dfg.png", [62, 190, 1835, 290], { x: M, y: 1.5, w: CW, h: 0.85, alt: "Bandeau DFGe du cas N3 : IRA en cours, DFGe non fiable, DFG cinétique" });
    await shot(s, "N3_1_patient_profil_renal.png", [52, 240, 760, 712], { x: M, y: 2.6, w: 5.4, h: 4.1, alt: "Profil de risque rénal du cas N3" });
    await shot(s, "N3_pourquoi_R-REN-12.png", [0, 70, 960, 480], { x: 6.3, y: 2.6, w: 6.43, h: 4.1, alt: "Fenêtre de provenance de la règle R-REN-12" });
  }

  // F — Cas Q8 et N2
  {
    const s = annex({
      title: "Annexe F — Bloquante (Q8) et dérogation (N2)", keys: ["LERONDEAU-2016", "CIRTACI-REIN-2.4", "DECRET-93-1155"], extra: "Captures, cas synthétiques Q8 et N2",
      notes: "En haut, le cas Q8 : un patient allergique à l'Omnipaque, à qui l'on propose du Mediscan. Les deux sont de l'iohexol, la même molécule : l'application bloque, et une prémédication ne lève pas ce blocage. En bas, le cas N2 : une alerte AVC chez un patient insuffisant rénal chronique, avec un dosage de créatinine trop ancien. Les deux avertissements sont maintenus, chacun avec l'identité du médecin et un motif écrit, ce qu'exige le code de déontologie. L'examen peut alors être signé sans retard. L'application n'empêche pas de soigner : elle oblige seulement à tracer la décision, ce qui protège aussi le médecin.",
    });
    s.addText("Bloquante : même molécule (Q8)", { x: M, y: 1.4, w: CW, h: 0.45, fontSize: 18, bold: true, color: C.accent2, margin: 0, isTextBox: true });
    await shot(s, "Q8_4_verification.png", [36, 248, 1880, 580], { x: M, y: 1.87, w: CW, h: 1.85, alt: "Alerte bloquante R-ALL-01, cas Q8" });
    s.addText("Avertissements maintenus avec motif (N2)", { x: M, y: 3.9, w: CW, h: 0.45, fontSize: 18, bold: true, color: C.accent3, margin: 0, isTextBox: true });
    await shot(s, "N2_4_verification_derogation.png", [36, 415, 1860, 770], { x: M, y: 4.35, w: CW, h: 2.45, alt: "Avertissements R-REN-02 et R-REN-03 maintenus avec motif, cas N2" });
  }

  // G — Glossaire
  {
    const s = annex({
      title: "Annexe G — Glossaire",
      notes: "Ce glossaire reprend les abréviations utilisées dans la présentation. Nous avons gardé les termes français du CIRTACI quand ils existent, comme IRA post-contraste ou DFGe, et les sigles anglais quand ils sont consacrés, comme CA-AKI et CI-AKI du consensus ACR et NKF, ou FHIR pour l'interopérabilité. Le principe ALADA signifie utiliser la dose la plus faible qui permet un diagnostic. La CNPV désigne le Centre national de pharmacovigilance en Tunisie, et l'ANMPS l'Agence nationale du médicament et des produits de santé. Les unités Hounsfield mesurent la densité au scanner, et donc le rehaussement apporté par l'iode.",
    });
    const g = [
      ["PCI", "Produit de contraste iodé"], ["IRA-PC", "IRA post-contraste (PC-AKI)"], ["CA-AKI", "IRA associée au contraste"],
      ["CI-AKI", "IRA induite par le contraste"], ["DFGe", "Débit de filtration glomérulaire estimé"], ["IRC", "Insuffisance rénale chronique"],
      ["KDIGO", "Kidney Disease: Improving Global Outcomes"], ["TSA", "Troncs supra-aortiques"], ["ALADA", "As Low As Diagnostically Acceptable"],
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
  console.log(`wrote ${OUT} (${slideNo} slides, 23 main + questions, ${citeOrder.length} references)`);
}

build().catch((e) => { console.error(e.message || e); process.exit(1); });
