"""Builds medflow_demo.mp4: the MedFlow workflow from A to Z, from real application renders.

Frames come from `capture.sh` (offscreen renders of synthetic cases) plus two deck cards rendered with
headless Chromium (`presentation.html?slide=N`). Each scene: slow zoom, a short French caption, fades.

    ../build/venv/bin/python make_video.py            # rehearse (checks every frame) then record
    ../build/venv/bin/python make_video.py --rehearse # check only
"""
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ASSETS = HERE / "assets"
WORK = HERE / "build_video"
OUT = HERE / "medflow_demo.mp4"
FONT = "/usr/share/fonts/noto/NotoSans-Bold.ttf"
W, H, FPS = 1920, 1080, 30
NAVY = "0x0F2942"

# (frame, seconds, caption) — story order: problem, setup, the doctor's five steps, other situations, roles.
SCENES = [
    ("deck:1", 4.0, ""),
    ("deck:2", 4.5, "Avant chaque injection : cinq vérifications, souvent en urgence"),
    ("premiere_mise_en_service.png", 4.0, "Première mise en service : l'administrateur crée les comptes"),
    ("connexion.png", 3.5, "Connexion : un compte par personne, verrouillage après 5 échecs"),
    ("Q4_0_accueil.png", 4.0, "Accueil du médecin : les demandes du service"),
    ("Q4_1_patient.png", 4.5, "Étape 1 · Patient : DFGe calculé (CKD-EPI 2021), dosage contrôlé"),
    ("Q4_1_patient_profil_renal.png", 4.0, "Étape 1 · Seuls les facteurs de risque reconnus"),
    ("Q4_2_produit.png", 4.5, "Étape 2 · Produit ≥ 350 mg I/mL, lot repris · panneau Décision en direct"),
    ("Q4_3_protocole.png", 4.5, "Étape 3 · Protocole préréglé : dose, durée, hydratation calculées"),
    ("CORR_3_protocole_a_verifier.png", 5.0, "Erreur de saisie : champs en rouge, corrections proposées"),
    ("CORR_3_protocole_corrige.png", 4.5, "Corrigé en un clic : 3 mL/s, cathéter 20 G"),
    ("Q4_4_verification.png", 4.5, "Étape 4 · Vérification : bloquante, avertissement, information"),
    ("Q4_4_verification_derogation.png", 4.5, "Avertissement maintenu = motif écrit, puis signature"),
    ("Q4_pourquoi_R-MED-01.png", 4.0, "« Pourquoi ? » : raison, source, version de chaque règle"),
    ("Q4_5_tracabilite.png", 5.0, "Étape 5 · Plan de prévention, lot, volume, créatinine à 48–72 h"),
    ("Q8_2_produit.png", 4.5, "Allergie : alternatives par règles, même molécule bloquée"),
    ("Q8_4_verification.png", 4.0, "Alerte bloquante : signature impossible"),
    ("N3_1_patient_dfg.png", 4.0, "IRA en cours détectée sur l'historique (KDIGO)"),
    ("N2_4_verification_derogation.png", 4.5, "Code AVC : jamais bloqué, décision motivée et tracée"),
    ("accueil_manipulateur.png", 3.5, "Accueil du manipulateur : injections à réaliser"),
    ("administration.png", 4.0, "Administration : comptes, produits, règles, journal d'audit"),
    ("deck:29", 4.0, ""),
]


def frame_path(name):
    return WORK / f"deck_{name[5:]}.png" if name.startswith("deck:") else ASSETS / name


def render_deck_cards():
    WORK.mkdir(exist_ok=True)
    for name, _, _ in SCENES:
        if name.startswith("deck:"):
            n = name[5:]
            subprocess.run(["chromium", "--headless=new", "--disable-gpu", "--no-sandbox", "--hide-scrollbars",
                            f"--window-size={W},{H}", "--virtual-time-budget=3000",
                            f"--screenshot={frame_path(name)}", f"file://{HERE}/presentation.html?slide={n}"],
                           check=True, capture_output=True)


def rehearse():
    missing = [n for n, _, _ in SCENES if not frame_path(n).exists()]
    for n in missing:
        print(f"REHEARSAL FAIL: frame missing for scene '{n}' -> {frame_path(n)}", file=sys.stderr)
    if not Path(FONT).exists():
        print(f"REHEARSAL FAIL: font not found {FONT}", file=sys.stderr)
        missing.append(FONT)
    if missing:
        sys.exit("REHEARSAL FAILED - run capture.sh first")
    print(f"REHEARSAL PASSED - {len(SCENES)} scenes, {sum(d for _, d, _ in SCENES):.0f} s")


def esc(text):
    return text.replace("\\", "\\\\").replace(":", "\\:").replace("'", "’").replace("%", "\\%")


def scene_clip(i, name, dur, caption):
    out = WORK / f"clip_{i:02d}.mp4"
    # Fit the render inside 1920x1080 on the app's navy, then a slow centred 3 % zoom: the frame is scaled up a
    # little more each frame (eval=frame) and a fixed-size centred crop keeps the output at 1920x1080.
    vf = (f"scale={W}:{H}:force_original_aspect_ratio=decrease,pad={W}:{H}:(ow-iw)/2:(oh-ih)/2:color={NAVY},"
          f"scale=w='{2 * W}*(1+0.03*t/{dur})':h=-2:eval=frame,crop={2 * W}:{2 * H}:x='(in_w-out_w)/2':y='(in_h-out_h)/2',scale={W}:{H}")
    if caption:
        vf += (f",drawtext=fontfile={FONT}:text='{esc(caption)}':fontsize=40:fontcolor=white"
               f":box=1:boxcolor=0x0F2942@0.88:boxborderw=22:x=(w-text_w)/2:y=h-text_h-56")
    vf += f",fade=t=in:st=0:d=0.25,fade=t=out:st={dur - 0.25:.2f}:d=0.25,format=yuv420p"
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-loop", "1", "-i", str(frame_path(name)),
                    "-vf", vf, "-t", f"{dur}", "-r", str(FPS), "-c:v", "libx264", "-preset", "medium",
                    "-crf", "20", str(out)], check=True)
    return out


def record():
    clips = [scene_clip(i, n, d, c) for i, (n, d, c) in enumerate(SCENES)]
    listing = WORK / "clips.txt"
    listing.write_text("".join(f"file '{c.name}'\n" for c in clips))
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", listing.name,
                    "-c", "copy", "-movflags", "+faststart", str(OUT)], check=True, cwd=WORK)
    shutil.rmtree(WORK)
    print(f"Video saved: {OUT}")


if __name__ == "__main__":
    render_deck_cards()
    rehearse()
    if "--rehearse" not in sys.argv:
        record()
